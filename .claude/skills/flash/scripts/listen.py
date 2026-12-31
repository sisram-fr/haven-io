# haven-io: writes what the board prints on its serial port to a file, without resetting it
# (DTR and RTS stay low when the port opens). Needs pyserial (in PlatformIO's Python).
#
#   listen.py <port> <log file> [seconds, default 600]
import sys
import time

import serial

if len(sys.argv) < 3:
    sys.exit("usage: listen.py <port> <log file> [seconds]")
port, log_path = sys.argv[1], sys.argv[2]
seconds = int(sys.argv[3]) if len(sys.argv) > 3 else 600

link = serial.Serial()
link.port = port
link.baudrate = 115200
link.timeout = 0.5
link.dtr = False  # do not reset the board when the port opens
link.rts = False
link.open()
end = time.time() + seconds
with open(log_path, "w", encoding="utf-8") as out:
    while time.time() < end:
        data = link.read(4096)
        if data:
            out.write(time.strftime("[%H:%M:%S] ") + data.decode("utf-8", "replace"))
            out.flush()
link.close()
