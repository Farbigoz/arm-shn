#!/usr/bin/env python
#
#  Original author: Andrey Skvortsov <andrej.skvortzov@gmail.com>
#  Rewritten for modern Python + hidapi (works on Windows and Linux)
#
# - License --------------------------------------------------------------
#
#  This program is free software; you can redistribute it and/or
#  modify it under the terms of the GNU General Public License
#  as published by the Free Software Foundation; either version 3
#  of the License, or (at your option) any later version.
#
#  This program is distributed in the hope that it will be useful,
#  but WITHOUT ANY WARRANTY; without even the implied warranty of
#  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#  GNU General Public License for more details.
#
#  You should have received a copy of the GNU General Public License
#  along with this program; if not, write to the Free Software Foundation,
#  Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
#
# - Change Log -----------------------------------------------------------
#  2026-11-27  Replaced the legacy pyusb 0.4 backend with hidapi feature
#              reports so the script works on modern Windows/Python without
#              replacing the HID driver.
#

import sys
import getopt
import logging

try:
    import hid
except ImportError:
    sys.stderr.write("ERROR: 'hidapi' package is required. Install it with:\n"
                     "    pip install hidapi\n")
    sys.exit(4)


VID = 0x16C0
PID = 0x05DF

log = logging.getLogger('mp709')


class relayState:
  off = 0
  on  = 1
  noChange = 3
  toggle = 4


class mp709:

  GET_INFO     = 0x1D
  SET_PORT     = 0xE7
  GET_PORT     = 0x7E

  REPORT_LEN   = 9          # report id byte + 8 data bytes

  def __init__(self, path, id):
    self.handle = None

    self.path = path
    self.open()
    if id != 0:
      info = self.getInfo()
      if info['id'] != id:
        self.close()
        raise ValueError()

  def __del__(self):
    if self.handle:
      self.close()

  def __str__(self):
    if self.handle:
      info = self.getInfo()
      str = " "
      str = str + "family (%d), " % info['family']
      str = str + "fw version (%d), " % info ['version']
      str = str + "id (%d), " % info['id']

      str = str + "state (%d)" % self.getPort()
    else:
      str = "No MP709 device"
    return str

  def open(self):
    if self.handle:
      self.close()

    self.handle = hid.device()
    self.handle.open_path(self.path)

  def close(self):
    if self.handle:
      self.handle.close()
    self.handle = None

  def _send(self, cmd):
    """Send a 7-byte command as a feature report (report id 0 + 7 bytes)."""
    self.handle.send_feature_report([0x00] + list(cmd) + [0x00] * (7 - len(cmd)))

  def _recv(self):
    """Read a feature report: 1 report-id byte + 8 data bytes."""
    return self.handle.get_feature_report(0x00, self.REPORT_LEN)

  def setPort(self, state):
    self._send((self.SET_PORT, 0x00 if state else 0x19))

  def getPort(self):
    self._send((self.GET_PORT,))
    buffer = self._recv()

    portOn  = 0x00
    portOff = 0x19
    return (buffer[2] == buffer[3]) and (buffer[2] == portOn)

  def getInfo(self):
    self._send((self.GET_INFO,))
    buffer = self._recv()

    family  = buffer[2]
    version = buffer[3] + buffer[4]*(1<<8)
    id      = buffer[8] + buffer[7]*(1<<8) + buffer[6]*(1<<16) + buffer[5]*(1<<24)

    return {'family': family, 'version': version, 'id': id}


class relaysControl:
  def __init__(self):
    self.state = relayState.noChange
    self.id = 0

  def enumerateRelays(self):
    relays = []
    for dev_info in hid.enumerate(VID, PID):
      try:
        relay = mp709(dev_info['path'], self.id)
      except (ValueError, OSError):
        pass
      else:
        relays.append(relay)
    if len(relays) == 0:
      log.info("No relay found")
      raise RuntimeWarning
    return relays

  def setState(self, state_in):
    states = {'on':       relayState.on,
              'off':      relayState.off,
              'noChange': relayState.noChange,
              'toggle':   relayState.toggle};
    try:
      state = states[state_in];
    except KeyError as e:
      log.error("Unsupported state, %s" % e)
      raise
    else:
      self.state = state

  def setId(self, id):
    self.id = int(id)

  def controlRelays(self, relays):
    for r in relays:
      if self.state in (relayState.on, relayState.off):
        r.setPort(self.state == relayState.on)
      elif self.state == relayState.toggle:
        r.setPort( not r.getPort() )

      log.info(r)

  def main(self):
    try:
      relays = self.enumerateRelays()
      self.controlRelays(relays)
    except:
      raise




def usage():
  print("Usage: mp709.py [--state 0] [--id 3758]")
  print("  -h | --help    : print this help")
  print("  -V | --version : version")
  print("  -s | --state   : control state of the relay. Possible values are: ")
  print("                   on, off, noChange, toggle")
  print("                   Default value is noChange.")
  print("  -i | --id      : control only relay with certain id. ")
  print("                   0 means control all relays. By default is 0")
  print("  -v | --verbose : increase verbosity")
  sys.exit(2)


def version():
  print("mp709.py, v. 1.1 2026/11/27 (hidapi port)")
  sys.exit(0)


def main(argv):
  control = relaysControl()
  logging.basicConfig(level = logging.NOTSET)
  verbose = 30

  try:
    opts, args = getopt.getopt(argv,
                               "hVs:i:v",
                               ["help", "version", "state=", "id=", "verbose"])
  except getopt.GetoptError as e:
    log.error("Unknown option: %s" % e)

    usage()

  try:
    if opts:
      for o, a in opts:
        if o in ("-h", "--help"):
          usage()
        elif o in ("-V", "--version"):
          version()
        elif o in ("-s", "--state"):
          control.setState(a)
        elif o in ("-i", "--id"):
          control.setId(a)
        elif o in ("-v", "--verbose"):
          verbose = max(0, verbose - 10)

    log.setLevel(verbose)
    control.main()
  except SystemExit as e:
    raise
  except Exception as e:
    log.error("Failed: %s" % e)
    sys.exit(3)

if __name__=="__main__":
  main(sys.argv[1:])
