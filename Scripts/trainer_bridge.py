#!/usr/bin/env python3
"""Bridge smart trainer (Bluetooth FTMS) <-> Wattlands over UDP on localhost.

Game receives:  "<watts> <cadence>"                at 127.0.0.1:47810
Game sends:     "grade <percent> [<gear factor>]" at 127.0.0.1:47811  -> trainer sets the resistance
                (grade already scaled by trainer difficulty. The gear factor from virtual
                shifting additionally scales grade, rolling resistance and CdA.)
                "erg <watts>"                     -> trainer holds the target watts (ERG, workout)

  python3 Scripts/trainer_bridge.py                 # find and connect to the first FTMS trainer
  python3 Scripts/trainer_bridge.py --name KICKR    # only devices whose name contains this
  python3 Scripts/trainer_bridge.py --simulate      # no trainer, generates test data
  python3 Scripts/trainer_bridge.py --selftest      # check parsers

Bluetooth requires the bleak package:  python3 -m pip install bleak
The trainer must not be connected to another app (another training game, the Wahoo app) at the same time.
"""
import argparse
import asyncio
import math
import struct
import time

FTMS_SERVICE = "00001826-0000-1000-8000-00805f9b34fb"
INDOOR_BIKE_DATA = "00002ad2-0000-1000-8000-00805f9b34fb"
CONTROL_POINT = "00002ad9-0000-1000-8000-00805f9b34fb"
GAME = ("127.0.0.1", 47810)
LISTEN = ("127.0.0.1", 47811)


def parse_indoor_bike_data(data):
    """FTMS Indoor Bike Data -> (watts, cadence, heart rate). None if the field is missing."""
    flags = int.from_bytes(data[0:2], "little")
    i = 2
    if not flags & 0x0001:
        i += 2  # instantaneous speed (present when "More Data" is NOT set)
    if flags & 0x0002:
        i += 2  # average speed
    cadence = None
    if flags & 0x0004:
        if len(data) >= i + 2:  # truncated packet: field missing instead of 0
            cadence = int.from_bytes(data[i:i + 2], "little") / 2  # unit 0.5 rpm
        i += 2
    if flags & 0x0008:
        i += 2  # average cadence
    if flags & 0x0010:
        i += 3  # total distance
    if flags & 0x0020:
        i += 2  # resistance level
    power = None
    if flags & 0x0040:
        if len(data) >= i + 2:
            power = int.from_bytes(data[i:i + 2], "little", signed=True)
        i += 2
    if flags & 0x0080:
        i += 2  # average power
    if flags & 0x0100:
        i += 5  # total energy, per hour, per minute
    heart_rate = None
    if flags & 0x0200 and len(data) >= i + 1:  # heart rate, when the trainer relays a strap
        heart_rate = data[i]
    return power, cadence, heart_rate


def parse_grade(message):
    """ "grade 5.2 [0.85]" from the game -> (grade %, gear factor). None for anything else (also nan/inf)."""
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


def simulation_command(grade_percent, gear_factor=1.0):
    """FTMS Control Point 0x11: wind 0, grade (0.01 %), Crr, CdA factor.
    The gear factor scales all three so shifting is noticeable on flat ground too."""
    grade = max(-32768, min(32767, round(grade_percent * gear_factor * 100)))
    crr = max(0, min(255, round(40 * gear_factor)))
    cda = max(0, min(255, round(51 * gear_factor)))
    return struct.pack("<BhhBB", 0x11, 0, grade, crr, cda)


def erg_command(watts):
    """FTMS Control Point 0x05: target watts in ERG mode (sint16, watts)."""
    return struct.pack("<Bh", 0x05, max(0, min(32767, round(watts))))


def parse_command(message):
    """Command from the game -> (FTMS packet, display text) or (None, "") for anything else."""
    parts = message.split()
    if len(parts) == 2 and parts[0] == "erg":
        try:
            watts = float(parts[1])
        except ValueError:
            return None, ""
        if not math.isfinite(watts):
            return None, ""
        watts = max(0.0, min(2000.0, watts))  # clamped like in the game
        if watts < 1.0:
            return None, ""  # 0 W means SIM in the game, not ERG brake
        return erg_command(watts), "ERG %.0f W" % watts
    sim = parse_grade(message)
    if sim is None:
        return None, ""
    return simulation_command(*sim), "grade %.1f %%, gear factor %.2f" % sim


class Udp(asyncio.DatagramProtocol):
    def __init__(self):
        self.transport = None
        self.command = None
        self.info = ""

    def connection_made(self, transport):
        self.transport = transport

    def datagram_received(self, data, addr):
        command, info = parse_command(data.decode(errors="ignore"))
        if command is not None:
            self.command, self.info = command, info

    def take_command(self):
        command, info, self.command, self.info = self.command, self.info, None, ""
        return command, info

    def send(self, watts, cadence, heart_rate=None):
        message = "%.0f %.0f" % (watts, cadence) + (" %d" % heart_rate if heart_rate else "")
        self.transport.sendto(message.encode(), GAME)


async def run_ble(args, udp):
    from bleak import BleakClient, BleakScanner

    def matches(device, adv):
        name = (device.name or adv.local_name or "").lower()
        return FTMS_SERVICE in adv.service_uuids and (not args.name or args.name.lower() in name)

    print("Searching for FTMS trainer (20 s) ...")
    device = await BleakScanner.find_device_by_filter(matches, timeout=20)
    if not device:
        raise SystemExit("No FTMS trainer found. Is it awake (pedal briefly) and not connected to another app?")
    print("Connecting to %s ..." % (device.name or device.address))

    async with BleakClient(device) as client:
        def on_data(_, data):
            # ponytail: if a trainer splits its data via "More Data", heart rate is missing when it arrives without power
            power, cadence, heart_rate = parse_indoor_bike_data(data)
            if power is not None:
                udp.send(power, cadence or 0, heart_rate)

        await client.start_notify(INDOOR_BIKE_DATA, on_data)
        # Control Point responses arrive as indications; without subscribing some trainers reject commands.
        # 0x80 <opcode> <result>: log everything except 0x01 (OK), otherwise a rejection would stay invisible.
        def on_control(_, data):
            if len(data) >= 3 and data[0] == 0x80 and data[2] != 0x01:
                print("Trainer rejects command 0x%02X (result 0x%02X)" % (data[1], data[2]))

        await client.start_notify(CONTROL_POINT, on_control)
        await client.write_gatt_char(CONTROL_POINT, b"\x00", response=True)  # Request Control
        print("Connected. Data goes to the game. Ctrl+C quits.")

        last_sent = 0.0
        while client.is_connected:
            # Only take a command when sending is allowed: otherwise a gear change would be lost during the throttle time
            if time.monotonic() - last_sent > 0.5:
                command, _ = udp.take_command()
                if command is not None:
                    await client.write_gatt_char(CONTROL_POINT, command, response=True)
                    last_sent = time.monotonic()
            await asyncio.sleep(0.25)
        print("Connection lost.")


async def run_simulation(udp):
    print("Simulation: sending test data to the game. Ctrl+C quits.")
    start = time.monotonic()
    while True:
        t = time.monotonic() - start
        udp.send(200 + 60 * math.sin(t / 8), 88)
        _, info = udp.take_command()
        if info:
            print("game reports %s" % info)
        await asyncio.sleep(0.25)


def selftest():
    # Flags 0x0044: speed, cadence, power. 30 km/h, 85 rpm, 250 W
    sample = bytes([0x44, 0x00, 0xB8, 0x0B, 0xAA, 0x00, 0xFA, 0x00])
    assert parse_indoor_bike_data(sample) == (250, 85, None), parse_indoor_bike_data(sample)
    # Power only, with "More Data" (no speed) and a negative value
    assert parse_indoor_bike_data(bytes([0x41, 0x00, 0xF6, 0xFF])) == (-10, None, None)
    # Without power field
    assert parse_indoor_bike_data(bytes([0x04, 0x00, 0x00, 0x00, 0xAA, 0x00])) == (None, 85, None)
    assert parse_indoor_bike_data(bytes([0x44, 0x00, 0xAA])) == (None, None, None)  # truncated
    # Flags 0x0344: plus energy (5 bytes) and heart rate 142
    hr_sample = bytes([0x44, 0x03]) + sample[2:] + bytes(5) + bytes([142])
    assert parse_indoor_bike_data(hr_sample) == (250, 85, 142), parse_indoor_bike_data(hr_sample)
    assert parse_indoor_bike_data(hr_sample[:-1]) == (250, 85, None)  # heart rate truncated
    assert parse_indoor_bike_data(bytes([0x41, 0x02, 0xFA])) == (None, None, None)  # power truncated, no heart rate from it
    assert parse_grade("grade 5.5") == (5.5, 1.0)
    assert parse_grade("grade 5.5 0.85") == (5.5, 0.85)
    assert parse_grade("grade 5.5 0.1") == (5.5, 0.5) and parse_grade("grade 5.5 9") == (5.5, 2.0)
    assert parse_grade("grade 80") == (25.0, 1.0)
    assert parse_grade("grade nan") is None and parse_grade("grade 1e400") is None and parse_grade("250 85") is None
    assert parse_grade("grade 1 2 3") is None and parse_grade("grade 1 x") is None and parse_grade("grade 5.5 inf") is None
    assert simulation_command(5.0) == bytes([0x11, 0x00, 0x00, 0xF4, 0x01, 40, 51])
    assert simulation_command(-2.5) == bytes([0x11, 0x00, 0x00, 0x06, 0xFF, 40, 51])
    # Gear 0.8x: grade, Crr and CdA shrink with it
    assert simulation_command(5.0, 0.8) == bytes([0x11, 0x00, 0x00, 0x90, 0x01, 32, 41])
    # ERG: 0x05 Set Target Power, 180 W as sint16 little endian
    assert erg_command(180) == bytes([0x05, 0xB4, 0x00])
    assert erg_command(99999) == erg_command(32767)
    assert parse_command("erg 180") == (bytes([0x05, 0xB4, 0x00]), "ERG 180 W")
    assert parse_command("erg 5000") == (erg_command(2000), "ERG 2000 W")  # clamped like in the game
    assert parse_command("erg 0")[0] is None and parse_command("erg -5")[0] is None  # 0 = SIM, no brake
    assert parse_command("erg nan")[0] is None and parse_command("erg 1e400")[0] is None
    assert parse_command("erg")[0] is None and parse_command("erg 200 3")[0] is None
    assert parse_command("grade 5.0 0.8") == (simulation_command(5.0, 0.8), "grade 5.0 %, gear factor 0.80")
    assert parse_command("250 85")[0] is None
    print("selftest ok")


async def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--name", help="only trainers whose name contains this")
    parser.add_argument("--simulate", action="store_true", help="send test data without a trainer")
    parser.add_argument("--selftest", action="store_true", help="check parsers and exit")
    args = parser.parse_args()
    if args.selftest:
        selftest()
        return

    loop = asyncio.get_running_loop()
    _, udp = await loop.create_datagram_endpoint(Udp, local_addr=LISTEN)
    await (run_simulation(udp) if args.simulate else run_ble(args, udp))


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        pass
