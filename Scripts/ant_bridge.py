#!/usr/bin/env python3
"""Bridge ANT+ (USB stick) <-> Wattlands over UDP on localhost.

Same protocol as trainer_bridge.py, the game stays unchanged:
  Game receives:  "<watts> <cadence> [<heart rate>]"  at 127.0.0.1:47810
  Game sends:     "grade <percent> [<gear factor>]"  at 127.0.0.1:47811
                  "erg <watts>"

  Scripts/.venv/bin/python Scripts/ant_bridge.py              # FE-C trainer, power meter and heart rate strap
  Scripts/.venv/bin/python Scripts/ant_bridge.py --no-power   # power only from the FE-C trainer
  Scripts/.venv/bin/python Scripts/ant_bridge.py --no-hr      # without heart rate strap
  Scripts/.venv/bin/python Scripts/ant_bridge.py --selftest   # check parsers

One-time:  python3 -m venv Scripts/.venv && Scripts/.venv/bin/pip install openant
(macOS additionally: brew install libusb)
The stick may only be claimed by one application; always start only one bridge.
"""
import argparse
import math
import queue
import socket
import struct
import threading
import time

GAME = ("127.0.0.1", 47810)
LISTEN = ("127.0.0.1", 47811)


def clamp(value, low, high):
    return max(low, min(high, value))


def cadence_value(cadence):
    """ANT+ reports 0xFF when there is no cadence."""
    return int(cadence) if cadence is not None and 0 <= cadence < 250 else 0


def parse_grade(message):
    """ "grade 5.2 [0.85]" from the game -> (grade %, gear factor). None for anything else."""
    parts = message.split()
    if len(parts) not in (2, 3) or parts[0] != "grade":
        return None
    try:
        grade = float(parts[1])
        factor = float(parts[2]) if len(parts) == 3 else 1.0
    except ValueError:
        return None
    if not (math.isfinite(grade) and math.isfinite(factor)):
        return None
    return max(-25.0, min(25.0, grade)), max(0.5, min(2.0, factor))


def parse_erg(message):
    """ "erg 180" -> watts (1..2000). None for 0 W (SIM in the game) and broken values."""
    parts = message.split()
    if len(parts) != 2 or parts[0] != "erg":
        return None
    try:
        watts = float(parts[1])
    except ValueError:
        return None
    if not math.isfinite(watts):
        return None
    watts = max(0.0, min(2000.0, watts))
    return watts if watts >= 1.0 else None


def track_resistance_command(grade_percent, gear_factor=1.0):
    """FE-C page 51: grade (bytes 5-6, 0.01 %, zero point at -200 %) and rolling resistance
    (byte 7, unit 0.00005). The gear factor scales grade and rolling resistance like in the
    FTMS bridge; page 51 has no air resistance (that is the wind simulation)."""
    grade = clamp(grade_percent * gear_factor, -200.0, 200.0)
    raw = clamp(int(round((grade + 200.0) * 100)), 0, 0xFFFE)  # 0xFFFF means "invalid"
    crr = clamp(int(round(0.0040 * gear_factor / 5e-5)), 0, 255)
    return bytes([0x33, 0xFF, 0xFF, 0xFF, 0xFF]) + struct.pack("<H", raw) + bytes([crr])


def target_power_command(watts):
    """FE-C page 49: target watts in 0.25 W, at most 4000 W."""
    return bytes([0x31, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF]) + struct.pack(
        "<H", clamp(int(round(watts * 4)), 0, 16000))


def command_for(message):
    """Command from the game -> (ANT+ packet, display text) or (None, "")."""
    if message.split()[:1] == ["erg"]:
        watts = parse_erg(message)
        if watts is None:
            return None, ""
        return target_power_command(watts), "ERG %.0f W" % watts
    sim = parse_grade(message)
    if sim is None:
        return None, ""
    return track_resistance_command(*sim), "grade %.1f %%, gear factor %.2f" % sim


class Game:
    """UDP to the game; commands go through a queue into the ANT+ thread."""

    def __init__(self):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.bind(LISTEN)
        self.sock.setblocking(False)
        self.commands = queue.Queue(maxsize=1)
        self.last_sent = 0.0
        self.heart_rate = 0
        self.heart_rate_time = float("-inf")
        self.power_meter_time = 0.0

    def set_heart_rate(self, heart_rate):
        if 20 <= heart_rate <= 250:
            self.heart_rate = heart_rate
            self.heart_rate_time = time.monotonic()

    def send(self, watts, cadence, from_power_meter=False):
        now = time.monotonic()
        if from_power_meter:
            self.power_meter_time = now
        elif now - self.power_meter_time < 2.0:
            return  # a power meter is delivering right now, not the trainer values in between
        if watts is None or now - self.last_sent < 0.25:
            return
        message = "%.0f %.0f" % (watts, cadence_value(cadence))
        if now - self.heart_rate_time < 5.0:  # after 5 s without a packet the strap is gone
            message += " %d" % self.heart_rate
        self.sock.sendto(message.encode(), GAME)
        self.last_sent = now

    def take_command(self):
        try:
            return self.commands.get_nowait()
        except queue.Empty:
            return None, ""

    def receive(self):
        """Read all pending packets; only the last command counts."""
        while True:
            try:
                data, _ = self.sock.recvfrom(256)
            except BlockingIOError:
                return
            command, info = command_for(data.decode(errors="ignore"))
            if command is None:
                continue
            try:
                self.commands.get_nowait()
            except queue.Empty:
                pass
            self.commands.put((command, info))

    def close(self):
        self.sock.close()


def run_ant(args):
    try:
        from openant.devices import ANTPLUS_NETWORK_KEY
        from openant.devices.fitness_equipment import FitnessEquipment
        from openant.devices.heart_rate import HeartRate
        from openant.devices.power_meter import PowerMeter
        from openant.easy.node import Node
    except ImportError:
        raise SystemExit("openant missing: Scripts/.venv/bin/pip install openant (don't forget libusb)")

    try:
        game = Game()
    except OSError as error:
        raise SystemExit("UDP port 47811 busy, is a bridge already running? (%s)" % error)
    node = None
    devices = []
    try:
        try:
            node = Node()
        except Exception as error:  # pyusb: no stick, claimed, or libusb missing
            raise SystemExit("No ANT+ USB stick found (%s)." % error)
        try:
            node.set_network_key(0x00, ANTPLUS_NETWORK_KEY)
        except Exception as error:
            raise SystemExit("ANT+ stick does not respond (%s)." % error)

        def on_trainer(page, name, data):
            # Fetch the command on every page; page 25 arrives several times per second
            command, info = game.take_command()
            if command is not None:
                trainer.send_acknowledged_data(list(command))
                if info:
                    print("game: %s" % info)
            # Pages 16/17 (common) carry no power, page 26 only the average
            if name == "standard_power":
                game.send(data.instantaneous_power, data.cadence)
            elif name == "standard_torque":
                game.send(data.average_power, None)

        def on_power(page, name, data):
            game.send(data.instantaneous_power, data.cadence, from_power_meter=True)

        def on_heart_rate(page, name, data):
            game.set_heart_rate(data.heart_rate)

        trainer = FitnessEquipment(node)
        trainer.on_device_data = on_trainer
        devices.append(trainer)
        if not args.no_power:
            power = PowerMeter(node)
            power.on_device_data = on_power
            devices.append(power)
        if not args.no_hr:
            heart = HeartRate(node)
            heart.on_device_data = on_heart_rate
            devices.append(heart)

        print("Searching for ANT+ devices. Ctrl+C quits.")
        thread = threading.Thread(target=node.start, name="ant-node", daemon=True)
        thread.start()
        while thread.is_alive():
            game.receive()
            time.sleep(0.05)
        print("ANT+ connection ended.")
    except KeyboardInterrupt:
        pass
    finally:
        for device in devices:
            try:
                device.close_channel()
            except Exception:
                pass
        if node is not None:
            try:
                node.stop()
            except Exception:
                pass
        game.close()


def selftest():
    # FE-C page 51: 5 % -> (5 + 200) * 100 = 20500 (0x5014), Crr 0.0040 -> 80
    assert track_resistance_command(5.0) == bytes([0x33, 0xFF, 0xFF, 0xFF, 0xFF, 0x14, 0x50, 80])
    # -2.5 % -> 19750 (0x4D26); gear factor 0.8: 5 % -> 4 % (20400 = 0x4FB0), Crr 64
    assert track_resistance_command(-2.5) == bytes([0x33, 0xFF, 0xFF, 0xFF, 0xFF, 0x26, 0x4D, 80])
    assert track_resistance_command(5.0, 0.8) == bytes([0x33, 0xFF, 0xFF, 0xFF, 0xFF, 0xB0, 0x4F, 64])
    assert track_resistance_command(-500.0) == bytes([0x33, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 80])
    # Page 49: target watts in 0.25 W, 180 W -> 720 (0x02D0)
    assert target_power_command(180) == bytes([0x31, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xD0, 0x02])
    assert target_power_command(99999) == bytes([0x31, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x80, 0x3E])

    assert parse_grade("grade 5.5") == (5.5, 1.0)
    assert parse_grade("grade 5.5 0.85") == (5.5, 0.85)
    assert parse_grade("grade 80") == (25.0, 1.0)
    assert parse_grade("grade nan") is None and parse_grade("250 85") is None
    assert parse_erg("erg 180") == 180.0 and parse_erg("erg 0") is None
    assert parse_erg("erg nan") is None and parse_erg("erg 5000") == 2000.0
    assert parse_erg("erg") is None and parse_erg("erg 1 2") is None
    assert command_for("erg 180")[0] == target_power_command(180)
    assert command_for("grade 5.0 0.8")[0] == track_resistance_command(5.0, 0.8)
    assert command_for("250 85")[0] is None

    # ANT+ reports 0xFF or 250+ for "no cadence"
    assert cadence_value(90) == 90 and cadence_value(255) == 0
    assert cadence_value(None) == 0 and cadence_value(250) == 0
    print("selftest ok")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--no-power", action="store_true", help="do not open a separate power meter channel")
    parser.add_argument("--no-hr", action="store_true", help="do not open a heart rate strap channel")
    parser.add_argument("--selftest", action="store_true", help="check parsers and exit")
    args = parser.parse_args()
    if args.selftest:
        selftest()
        return
    run_ant(args)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
