#!/usr/bin/env python3
"""Reference check of the FIT export (9.2).

Reads the file that the automation test Wattlands.Ride.Fit writes to Saved/Check/fit-selftest.fit,
using fitparse (MIT license, Scripts/vendor), and checks header, checksums and content.
Usage: python3 -I Scripts/fit_check.py <file.fit>
"""
import calendar
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "vendor"))
import fitparse  # noqa: E402  (path must be set before the import)

# Values from the test: four points one second apart, starting at 1700000000
START = 1700000000
POWERS = [200, 210, 220, 200]


def unix(when):
    """fitparse returns naive UTC timestamps (FIT epoch already applied); back to Unix seconds without timezone."""
    return calendar.timegm(when.utctimetuple())


def check(path):
    fit = fitparse.FitFile(path)  # raises FitCRCError on a broken header or file checksum
    fit.parse()
    messages = list(fit.get_messages())

    def only(kind):
        found = [m for m in messages if m.name == kind]
        assert found, "no %s message" % kind
        return found

    def field(message, name):
        value = message.get_value(name)
        assert value is not None, "%s.%s missing" % (message.name, name)
        return value

    file_id = only("file_id")[0]
    assert field(file_id, "type") == "activity", field(file_id, "type")
    assert unix(field(file_id, "time_created")) == START
    assert field(file_id, "product_name") == "Wattlands", field(file_id, "product_name")

    records = only("record")
    assert len(records) == len(POWERS), "%d instead of %d points" % (len(records), len(POWERS))
    times = [field(r, "timestamp") for r in records]
    assert [unix(t) for t in times] == [START + i for i in range(len(POWERS))], times
    assert [field(r, "power") for r in records] == POWERS
    assert field(records[0], "heart_rate") == 120
    assert records[3].get_value("heart_rate") is None  # no sensor: 0xFF instead of 0 bpm
    assert records[3].get_value("cadence") == 0  # 0 pedal strokes is a valid value in FIT
    assert field(records[2], "cadence") == 87
    assert abs(field(records[1], "altitude") - 13.0) < 0.5, field(records[1], "altitude")
    assert abs(field(records[1], "speed") - 7.0) < 0.01
    assert field(records[0], "distance") == 0
    assert field(records[2], "distance") > field(records[1], "distance") > 0
    # 58.2: a ride on the trainer has no position, so Strava draws no map
    assert all(r.get_value("position_lat") is None and r.get_value("position_long") is None for r in records)

    device = only("device_info")[0]
    assert field(device, "product_name") == "Wattlands", field(device, "product_name")
    assert field(device, "device_index") == "creator", field(device, "device_index")

    session = only("session")[0]
    assert field(session, "sport") == "cycling", field(session, "sport")
    # 58.2: Strava shows "Virtual Ride"
    assert field(session, "sub_sport") == "virtual_activity", field(session, "sub_sport")
    assert field(session, "num_laps") == 1
    assert abs(field(session, "total_elapsed_time") - 3.0) < 0.001
    assert abs(field(session, "total_distance") - 21.0) < 0.5  # 3 s × 7 m/s
    assert field(session, "avg_power") == 207  # (200+210+220+200)/4
    assert field(session, "max_heart_rate") == 130
    assert field(session, "avg_cadence") == 86  # 85/86/87, the point without pedal strokes does not count

    lap = only("lap")[0]
    assert field(lap, "event") == "lap" and field(lap, "event_type") == "stop"
    assert field(lap, "sub_sport") == "virtual_activity", field(lap, "sub_sport")

    activity = only("activity")[0]
    assert field(activity, "num_sessions") == 1
    assert field(activity, "event") == "activity"


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("Usage: fit_check.py <file.fit>")
    try:
        check(sys.argv[1])
    except Exception as error:  # noqa: BLE001 — any deviation is a failure, with text
        print("FIT check failed: %s: %s" % (type(error).__name__, error))
        sys.exit(1)
    print("FIT check passed: %s" % sys.argv[1])
