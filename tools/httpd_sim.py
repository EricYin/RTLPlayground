#!/usr/bin/env python3
"""Serve files from the current directory and provide the example device API."""

import json
import os
import secrets
from random import randint
from threading import Timer
import time
import re
import argparse
from email.parser import BytesParser
from email.policy import default
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, unquote, urlsplit

from port_map import port_map

MACHINES = Path(__file__).resolve().parents[1] / "machine"
DEFAULT_MACHINE = "LIANGUO_LG_SG5T1_WEB"

HOST = "0.0.0.0"
PORT = 8081
PASSWORD = "1234"
VERBOSE = False
N_COUNTERS = 52
VLAN_MAX_ID = 4094
L2_MAX_TRANSFER = 5

ROOT = Path.cwd().resolve()


def machine_profile(selector):
    """Read product identity, front-panel numbering and SFP slots from the build inputs."""
    path = Path(selector)
    if path.suffix in (".c", ".h"):
        # A PCB can have several retail names. A direct path selects only the board.
        source = path.with_suffix(".c")
        if path.parent.resolve() == MACHINES:
            source = MACHINES / "pcb" / source.name
        entry = {"friendly_name": "GENERIC_PCB", "pcb": source.stem}
    else:
        entries = json.loads((MACHINES / "machines.json").read_text(encoding="utf-8"))
        matches = [item for item in entries if item["machine"] == selector]
        if len(matches) != 1:
            raise ValueError(f"expected one registry entry for {selector!r}")
        entry = matches[0]
        source = MACHINES / "pcb" / (entry["pcb"] + ".c")

    text = re.sub(r'/\*.*?\*/|//[^\n]*', '', source.read_text(encoding="utf-8"), flags=re.S)
    panel = port_map(text)
    sfp = [False] * (len(panel) + 1)
    # SDS0 and SDS1 are logical MACs 3 and 8 (machine.h).
    for slot in re.findall(r'\.sds_settings\[([01])\]\.usage\s*=\s*SDS_SFP\b', text):
        sfp[panel[(3, 8)[int(slot)]]] = True
    return {**entry, "phys_to_log_port": sorted(panel, key=panel.get), "is_sfp": sfp}


machine_config = machine_profile(DEFAULT_MACHINE)
PORTS = len(machine_config["phys_to_log_port"])
l2_entries = [
    { "mac": "00:01:2f:00:00:01", "vlan":"001", "type":'l', "port":7, "idx":0x10 },
    { "mac": "00:06:78:00:00:02", "vlan":"001", "type":'l', "port":7, "idx":0x20 },
    { "mac": "00:01:2e:00:00:03", "vlan":"001", "type":'s', "port":7, "idx":0x30 },
    { "mac": "60:7d:09:00:00:04", "vlan":"001", "type":'l', "port":7, "idx":0x40 },
    { "mac": "1c:2a:a3:00:00:05", "vlan":"001", "type":'l', "port":7, "idx":0x50 },
    { "mac": "1c:2a:a3:00:00:06", "vlan":"001", "type":'s', "port":7, "idx":0x60 },
    { "mac": "02:e0:4c:00:00:07", "vlan":"001", "type":'l', "port":7, "idx":0x70 },
    { "mac": "00:e0:4c:00:00:08", "vlan":"001", "type":'l', "port":4, "idx":0x80 },
    { "mac": "1c:2a:a3:00:00:09", "vlan":"001", "type":'l', "port":9, "idx":0x90 },  # CPU-Port
    { "mac": "3c:8c:f8:00:00:0a", "vlan":"001", "type":'l', "port":7, "idx":0xa0 },
    { "mac": "00:01:2e:00:00:0b", "vlan":"001", "type":'l', "port":7, "idx":0xb0 },
    { "mac": "00:01:2f:00:01:01", "vlan":"001", "type":'l', "port":7, "idx":0xc0 }
]

state = {
    "port_leds": True,
    "lldp_enabled": False,
    "vlans": {},
    "pvid": {},
    "cmd_history": [],
    "reboot_schedule": (0, 0),
    "mgmt_vlan": 1,
    "lacp_enabled": True,
    "lags": [
                {"lagNum":0,"type":"static","members":[],"hash":"3f"},
                {"lagNum":1,"type":"lacp","members":[5,6],"active_members":[6],"valid":1,"aggregator":"ce654f01cb99","hash":"7e"},
                {"lagNum":2,"type":"static","members":[],"hash":"3f"},
                {"lagNum":3,"type":"static","members":[],"hash":"3f"}
            ],
    "lacp": [
                {"cfg":[],"aggValid":0,"agg":"000000000000","members":[]},
                {"cfg":[5,6], "aggValid": 1, "agg": "ce654f01cb99", "members": [5]},
                {"cfg":[],"aggValid":0,"agg":"000000000000","members":[]},
                {"cfg":[],"aggValid":0,"agg":"000000000000","members":[]}
            ],
    "lacp_ports": []
}

hashTag = {"spa":    1,
           "smac":   2,
           "dmac":   4, 
           "sip":    8,
           "dip":   16,
           "sport": 32,
           "dport": 64,
          }

tx_g = [0] * PORTS
rx_g = [0] * PORTS
tx_b = [0] * PORTS
rx_b = [0] * PORTS
last_called = int(time.time())
started = int(time.time())

sessions = set()
uploaded_config = None

def vprint(string):
    if VERBOSE:
        print(string)

class Handler(SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        self._update_lacp_ports()         # Initialize LACP ports
        super().__init__(*args, directory=str(ROOT), **kwargs)

    def api_handlers(self,query):
        return {
            "/bandwidth.json": self._api_bandwidth,
            "/cmd_log": self._api_cmd_log,
            "/counters.json": self._api_counters,
            "/debug": self._api_debug,
            "/eee.json": self._api_eee,
            "/information.json": self._api_information,
            "/isolation.json": self._api_isolation,
            "/l2.json": lambda: self._api_l2(query),
            "/lldp.json": self._api_lldp,
            "/lag.json": self._api_lag,
            "/mirror.json": self._api_mirror,
            "/multicast.json": self._api_multicast,
            "/ports.json": self._api_ports,
            "/traffic.json": self._api_traffic,
            "/storm.json": self._api_storm,
            "/stp.json": self._api_stp,
            "/stpcnt.json": self._api_stpcnt,
            "/vlan.json": lambda: self._api_vlan(query),
            "/vlanlist.json": self._api_vlanlist,
        }

    def _send(self, status, body=b"", content_type="text/plain",
              headers=()):
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        for name, value in headers:
            self.send_header(name, value)
        self.end_headers()
        if body:
            self.wfile.write(body)

    def _json(self, value, headers=()):

        body = json.dumps(value, separators=(",", ":")).encode("utf-8")
        return self._send(
            200, body, "application/json", headers=headers
        )

    def _redirect(self, location, headers=()):
        return self._send(
            302, headers=(("Location", location), *headers)
        )

    def _session(self):
        for item in self.headers.get("Cookie", "").split(";"):
            name, _, value = item.strip().partition("=")
            if name == "session" and value in sessions:
                return value
        return None

    def _authenticated(self):
        return self._session() is not None

    def _protected(self):
        if not self._authenticated():
            self._send(401, b"Unauthorized\n")
            return True
        return False

    @staticmethod
    def _int_param(query, name):
        try:
            return int(query.get(name, ["0"])[0], 0)
        except ValueError:
            return 0

    def _api_response(self, path, query):
        handler = self.api_handlers(query).get(path)
        return handler() if handler else {}

    def do_GET(self):
        global uploaded_config

        parsed = urlsplit(self.path)
        path = unquote(parsed.path)
        query = parse_qs(parsed.query)

        if path in self.api_handlers(None).keys():
            if self._protected():
                return
            if path == "/vlan.json":
                match = re.fullmatch(r"vid=([0-9]+)", parsed.query)
                if not match or not 1 <= int(match[1]) <= VLAN_MAX_ID:
                    return self._send(400)
                if int(match[1]) not in state["vlans"]:
                    return self._send(404)
            result = self._api_response(path, query)
            if isinstance(result, tuple):
                body, content_type = result
                return self._send(200, body, content_type)
            return self._json(
                result,
                headers=(("Cache-Control", "no-cache"),)
                if path in ("/status.json", "/counters.json")
                else (),
            )

        if path == "/config" and uploaded_config is not None:
            if self._protected():
                return
            return self._send(200, uploaded_config, "text/plain")

        if not self._authenticated() and path not in ("/login.html", "/favicon.ico"):
            if path not in ("/", "/index.html"):
                return self._redirect("/login.html")
            path = "/login.html"

        # Resolve files under ROOT only; reject path traversal.
        relative = path.lstrip("/") or "index.html"
        target = (ROOT / relative).resolve()
        if target != ROOT and ROOT not in target.parents:
            return self._send(404, b"Not found\n")

        if not target.is_file():
            return self._send(404, b"Not found\n")

        try:
            data = target.read_bytes()
        except OSError:
            return self._send(404, b"Not found\n")

        import mimetypes

        mime = mimetypes.guess_type(str(target))[0] or "application/octet-stream"
        cache = "no-store" if mime == "text/html" else "max-age=60, must-revalidate"
        return self._send(
            200,
            data,
            f"{mime}",
            headers=(("Cache-Control", cache),),
        )

    def do_POST(self):
        global uploaded_config, state, started

        path = urlsplit(self.path).path

        if path == "/login":
            form = self._read_urlencoded_form()
            if form.get("pwd", [""])[0] == PASSWORD:
                token = secrets.token_urlsafe(32)
                sessions.add(token)
                return self._redirect(
                    "/index.html",
                    headers=((
                        "Set-Cookie",
                        f"session={token}; Path=/; SameSite=Strict; HttpOnly",
                    ),),
                )
            return self._redirect("/login.html?error=1")

        if path == "/logout":
            if self.headers.get("Content-Length", "0") != "0":
                return self._send(400)
            sessions.discard(self._session())
            return self._send(303, headers=(
                ("Location", "/login.html"),
                ("Set-Cookie", "session=; Path=/; Max-Age=0; SameSite=Strict; HttpOnly"),
                ("Cache-Control", "no-store"),
            ))

        if self._protected():
            return

        if path == "/cmd":
            command = self._read_raw()
            vprint(f"Received command: '{command}'")
            try:
                response, missing = self.parse_cmd(command)
            except ValueError as error:
                return self._send(400, f"Error: {error}\n".encode())

            if missing:
                return self._send(501, f"httpd_sim: no handler for {' '.join(missing)}\n".encode())

            if response is not None:
                return self._send(200, response, "text/plain")

            return self._send(
                200,
                b"<!DOCTYPE html> <html><head><title>Upload OK</title></head>"
                b"<body><h1>Command executed successully</h1></html>",
                "text/html",
            )

        if path in ("/upload", "/config"):
            if self.headers.get_content_type() != "multipart/form-data":
                return self._send(400, b"Expected multipart/form-data\n")

            parts = self._read_multipart()
            if parts is None:
                return self._send(400, b"Bad multipart request\n")

            file_data = next(
                (
                    data for content_type, data in parts
                    if content_type == "application/octet-stream"
                ),
                None,
            )
            if file_data is None:
                return self._send(
                    400, b"No application/octet-stream part\n"
                )

            if path == "/config":
                uploaded_config = file_data
            else:
                sessions.clear()
                started = int(time.time())

            return self._send(
                200,
                b"<!DOCTYPE html> <html><head><title>Upload OK</title></head>"
                b"<h1>File uploaded successfully</h1></body></html>",
                "text/html",
            )

        return self._send(404, b"Not found\n")

    def _read_raw(self):
        length = int(self.headers.get("Content-Length", "0"))
        raw = self.rfile.read(length).decode("utf-8", errors="replace")
        return raw

    def _read_urlencoded_form(self):
        length = int(self.headers.get("Content-Length", "0"))
        raw = self.rfile.read(length).decode("utf-8", errors="replace")
        return parse_qs(raw)

    def _read_multipart(self):
        length = int(self.headers.get("Content-Length", "0"))
        raw = self.rfile.read(length)
        content_type = self.headers.get("Content-Type", "")
        message = BytesParser(policy=default).parsebytes(
            b"Content-Type: "
            + content_type.encode("utf-8")
            + b"\r\nMIME-Version: 1.0\r\n\r\n"
            + raw
        )

        if not message.is_multipart():
            return None

        parts = []
        for part in message.iter_parts():
            parts.append((
                part.get_content_type(),
                part.get_payload(decode=True) or b"",
            ))
        return parts

    def parse_cmd(self, cmdstring):
        response = bytearray()
        missing = []
        for cmd in cmdstring.splitlines():
            pieces = cmd.split()
            if not pieces:
                continue
            handler = self.get_parsers().get(pieces[0])
            if handler is None:
                print(f"httpd_sim: no handler for '{cmd}'")
                missing.append(pieces[0])
                continue
            result = handler(pieces)
            if pieces != ["led"] and pieces[:2] != ["led", "debug"]:
                state["cmd_history"].append(cmd.strip())
            if result is not None:
                response.extend(result)
                response.extend(b"\n")
        return response, missing

    def get_parsers(self):
        return {
            "vlan": self._parse_vlan,
            "lldp": self._parse_lldp,
            "led": self._parse_led,
            "pvid": self._parse_pvid,
            "dns": self._parse_dns,
            "ntp": self._parse_ntp,
            "reboot": self._parse_reboot,
            "lag": self._parse_lag,
            "laghash": self._parse_laghash,
        }

    def _parse_vlan(self, pieces):
        if len(pieces) < 2 or not pieces[1].isdecimal():
            raise ValueError("Invalid VLAN ID")
        vid = int(pieces[1])
        vlans = state["vlans"]
        args = pieces[2:]
        if args == ["mgmt"] and (not vid or vid in vlans):
            state["mgmt_vlan"] = vid
            return
        if not 1 <= vid <= VLAN_MAX_ID:
            raise ValueError("Invalid VLAN ID")
        if args == ["d"]:
            if vid == state["mgmt_vlan"]:
                raise ValueError("Move management before deleting this VLAN")
            vlans.pop(vid, None)
            return
        name = vlans.get(vid, {}).get("name", "")
        if args and args[0] in ("mgmt", "d"):
            raise ValueError("Invalid VLAN command")
        if args and (args[0] == "-" or args[0][0].isalpha()):
            name = args.pop(0)
            if name == "-":
                name = ""
        tagged, untagged = [], []
        for arg in args:
            port = int(arg.removesuffix("t"))
            if not 1 <= port <= PORTS or port in tagged or port in untagged:
                raise ValueError("Invalid VLAN member")
            (tagged if arg.endswith("t") else untagged).append(port)
        vlans[vid] = dict(name=name, tagged_members=tagged, untagged_members=untagged)

    def _parse_pvid(self, pieces):
        port, vid = map(int, pieces[1:])
        if not 1 <= port <= PORTS:
            raise ValueError("Invalid port")
        ports = next((g["members"] for g in state["lags"] if port in g["members"]), [port])
        if vid:
            vlan = state["vlans"].get(vid)
            if not vlan:
                raise ValueError("VLAN does not exist")
            if not set(ports) <= set(vlan["tagged_members"] + vlan["untagged_members"]):
                raise ValueError("PVID requires VLAN membership")
        state["pvid"].update(dict.fromkeys(ports, vid))

    def _parse_lag(self, pieces):
        global state
        
        lagNum = int(pieces[1]) - 1   # convert to internal index
        current_hash = state["lags"][lagNum]["hash"]
        delete = lacp = False         # default setup a static lag
        if not pieces[2].isdigit():   # got a command
            delete = pieces[2]=="d"   # delete lag
            lacp = pieces[2]=="lacp"  # setup LACP based lag
            if lacp and pieces[3]=="off":  # delete LACP based lag
                delete = True
                lacp = False
                ports = []
            else:
                ports = [int(port) for port in pieces[3:]] 
        else:
            ports = [int(port) for port in pieces[2:]] 
        bitmask = 0
        for port in ports:
            bitmask |= 1 << (port - 1)
        if delete:
            # reset global LAG & LACP data to return in lag.json
            state["lacp"][lagNum] = {"cfg":[],"aggValid":0,"agg":"000000000000","members":[]}
            state["lags"][lagNum] = {"lagNum":lagNum,"type":"static","members":[],"hash":current_hash}

            # check if LACP is still to be active
            state["lacp_enabled"] = any([l["aggValid"] for l in state["lacp"]])
            result = f'port_lag_members_set, lag: {lagNum:02x}, members: 0x{bitmask:04x}'
        elif lacp:
            # Update global LAG data to return in lag.json
            state["lacp_enabled"] = True
            state["lags"][lagNum] = {
                "lagNum":lagNum,
                "type":"lacp",
                "members": ports,
                "active_members":[],
                "valid": False,
                "aggregator":"000000000000",
                "hash":current_hash
            }
            for port in ports:
              
              rt = randint(10,25)
              Timer(rt, self._activate_lacp_member,args=(lagNum, port,)).start()
            result = f'port_lag_members_set, lag: {lagNum:02x}, members: 0x{bitmask:04x}'
        else:
            # Update global LAG data to return in lag.json
            state["lags"][lagNum] = {
                "lagNum": lagNum,
                "type":"static",
                "members":ports,
                "hash":current_hash
            }
            result = f'port_lag_members_set, lag: {lagNum:02x}, members: 0x{bitmask:04x}'
        self._update_lacp_ports()
        return result.encode("utf-8")

    def _parse_laghash(self, pieces):
        lagNum = int(pieces[1]) - 1
        bitmask = 0
        for tag in pieces[2:]:
            bitmask |= hashTag[tag]
        # Update global LAG data to return in lag.json
        hashValue = f'{bitmask:02x}'
        state["lags"][lagNum]["hash"] = hashValue
        result = f'port_lag_hash_set, lag: {lagNum:02x}, hash: {hashValue}'
        return result.encode("utf-8")

    def _activate_lacp_member(self, lagNum, port):
        global state
        
        lag = state["lags"][lagNum]
        # note that the user can delete the LACP before the timer
        # triggered task is run. Guard for this by check the type
        if lag["type"]!="lacp":
            return
            
        active = randint(0, 100) < 90     # randomly allow a member activation to fail
        if active:
          lag["valid"] = 1
          lag["active_members"].append(port)

          if lag["aggregator"]=="000000000000" and active:
            # Random locally administered, unicast MAC address
            mac = bytearray(secrets.token_bytes(6))
            mac[0] = (mac[0] | 0x02) & 0xFE  # Set local bit; clear multicast bit

            lag["aggregator"] = "".join(f"{byte:02x}" for byte in mac)
            
        vprint(f'Updated LAG for port({port}): {lag}')
        self._update_lacp_ports()
        
    def _update_lacp_ports(self):
        global state
        
        # Initialize ports
        lacp_ports = [{"p":i,"lag":255,"a":"00","pt":"00","rs":0,"rx":"0000","psys":"000000000000"} 
                      for i in range(1, PORTS + 1)]
        # Determine LACP ports
        for lag in state["lags"]:
            if lag["type"]!="lacp":
                continue

            for port in lag["members"]:
                if port in lag.get("active_members",[]):
                    lacp_ports[port-1] = {"p": port,
                                          "lag": lag["lagNum"] + 1,
                                          "a": lag["aggregator"][2:4],
                                          "pt": lag["aggregator"][-2:],
                                          "rs":4,
                                          "rx":"0003",
                                          "psys": lag["aggregator"]
                                        }
                else:
                    lacp_ports[port-1] = {"p": port,
                                          "lag":lag["lagNum"] + 1,
                                          "a":"07",
                                          "pt":"40",
                                          "rs":0,
                                          "rx":"0000",
                                          "psys":"000000000000"}
        state['lacp_ports'] = lacp_ports
    def _parse_lldp(self, pieces):
        global state
        state["lldp_enabled"] = (pieces[0] == "on")

    def _parse_ntp(self, pieces):
        global state
        return b"NTP on, server ntp.aliyun.com, address 0.0.0.0, interval 60 min, timezone +08:00, dst off\nTime not synchronised"

    def _parse_led(self, pieces):
        if pieces == ["led"]:
            return b"ports on" if state["port_leds"] else b"ports off"
        if len(pieces) == 3 and pieces[1] == "ports" and pieces[2] in ("on", "off"):
            state["port_leds"] = pieces[2] == "on"
            return b"OK"
        if pieces[:2] == ["led", "debug"]:
            normal = "slow" if machine_config.get("separate_sys_led") else "on"
            if len(pieces) == 3 and pieces[2] in ("off", "fast", "slow", "on", "normal"):
                state["sys_led"] = normal if pieces[2] == "normal" else pieces[2]
            elif len(pieces) != 2:
                raise ValueError("led debug [off|fast|slow|on|normal]")
            return f"sys {state.get('sys_led', normal)} normal {normal}".encode()
        raise ValueError("led [ports on|off | debug [off|fast|slow|on|normal]]")

    def _parse_reboot(self, pieces):
        if pieces == ["reboot", "schedule"]:
            return ("%d %d" % state["reboot_schedule"]).encode()
        if pieces[1:2] == ["schedule"] and len(pieces) == 4:
            try:
                days, minute = map(int, pieces[2:])
                if 0 <= days <= 127 and 0 <= minute <= 1439:
                    state["reboot_schedule"] = (days, minute)
                    return b"OK"
            except ValueError:
                pass
        return b"Usage: reboot schedule [<days> <minute>]"

    def _parse_dns(self,pieces):
        global state
        return b"DNS servers 0.0.0.0 0.0.0.0, from DHCP 0.0.0.0"

    def _api_storm(self):
        global state
        return [
            {
                "port": i,
                "bcast":  {"enabled": (i==3), "unit":("kbit/s" if i != 3 else "pps"), "rate": ("0x000000" if i !=3 else "0x000037") },
                "mcast":  {"enabled": (i==3), "unit":("kbit/s" if i != 3 else "pps"), "rate": ("0x000000" if i !=3 else "0x000047") },
                "ucast":  {"enabled": (i==3), "unit":"pps", "rate": ("0x000000" if i !=3 else "0x000057") },
                "umcast": {"enabled": (i==3), "unit":("kbit/s" if i != 3 else "pps"), "rate": ("0x000000" if i !=3 else "0x000031") }
            }
            for i in range(1, PORTS + 1)
        ]
    def _api_stp(self):
        return {
            "on":True,
            "type":"rstp",
            "prio":8,
            "hello":2,
            "maxage":20,
            "fwd":15,
            "txhold":6,
            "bh": "flood",
            "pcs": "short",
            "rootPrio":"8000",
            "rootMac":"060f00124737",
            "myMac":"060f00124737",
            "cost":"00000000",
            "weRoot":True,
            "rootPort":False,
            "tc":"0000",
            "ports":[
                ({"p":i,"lag":0,"mbr":[],"st":3,"role":2,"f":5,"pc":"00000000","prio":128,"p2":0,"db":"8000060f00124737","dp":"8009","dc":"00000000"})
                for i in range(1, PORTS + 1)
            ] + [
                {"p":102,"st":3,"role":2,"f":69,"pc":"00000000","mbr":[6],"prio":128,"p2":0,"lk":1,"lg":0,"db":"8000060f00124737","dp":"8066","dc":"00000000"}
            ]
        }

    def _api_stpcnt(self):
        return {
                "on":True,
                "hz":50,
                "tc":"0002",
                "ports":[(
                    {"p":i,"c":"000000000000927000000000000000004903"} if i == 1 else
                    {"p":i,"c":"000091c60000000300000002000000000008"} if i == 2 else
                    {"p":i,"c":"000091c80000000300000002000000030009"} if i == 3 else
                    {"p":i,"c":"00000000000000000000000000000000ffff"} ) for i in range(1, PORTS + 1)
                ]
            }

    def _api_ports(self):
        global last_called, machine_config
        now = max(int(time.time()), last_called + 1)
        elapsed = now - last_called
        ports = []

        for i in range(1, PORTS + 1):
            n = i - 1
            item = {
                "port": i,
                "name": "",
                "isSFP": machine_config["is_sfp"][i] == 1,
                "enabled": int(i % 4 != 0),
                "mtu": f"0x{16383 if i % 2 else 1522:04x}",
            }

            if machine_config["is_sfp"][i]:
                item.update({
                    "sfp_vendor": "OEM",
                    "sfp_model": "10G-SFP+",
                    "sfp_serial": "12345678",
                    "sfp_options": "0x68",
                    "sfp_temp": f"0x{0x28fb + secrets.randbelow(100):04x}",
                    "sfp_vcc": f"0x{0x7eda + secrets.randbelow(100):04x}",
                    "sfp_txbias": f"0x{0x0d24 + secrets.randbelow(100):04x}",
                    "sfp_txpower": f"0x{0x14bd + secrets.randbelow(100):04x}",
                    "sfp_rxpower": "0x0000",
                    "sfp_laser": "0x0000",
                })
            else:
                if i == 1:
                    item["adv"] = [ "2.5G" ]
                elif i == 2:
                    item["adv"] = [ "10M-HD", "10M-FD" ]
                else:
                    item["adv"] = [ "100M-HD" ]

            ports.append(item)

        last_called = now
        return ports

    def _api_multicast(self):
        now = time.monotonic()
        activity = []
        for port in range(1, PORTS + 1):
            rates = (2, 4, 12, 36) if port % 2 else (0, 0, 0, 0)
            activity.append([port, *(f"0x{int(now * rate):016x}" for rate in rates)])
        return {"igmp": False, "groups": [], "activity": activity}

    def _api_traffic(self):
        global last_called, machine_config
        now = max(int(time.time()), last_called + 1)
        elapsed = now - last_called
        ports = []

        for i in range(1, PORTS + 1):
            n = i - 1
            if i % 2:
                rate = 2_400_000_000 if i == 1 else 950_000_000
                tx_g[n] += rate * elapsed
                rx_g[n] += rate * elapsed
                tx_b[n] += rate * elapsed // 10_000_000
                rx_b[n] += rate * elapsed // 10_000_000
            item = {
                "port": i,
                "name": "",
                "link": ("10G" if i == 1 else "100M-HD") if i % 2 else "DOWN",
                "macs": "0x01",
                "txG": f"0x{tx_g[n]:016x}",
                "txB": f"0x{tx_b[n]:016x}",
                "rxG": f"0x{rx_g[n]:016x}",
                "rxB": f"0x{rx_b[n]:016x}",
            }
            ports.append(item)

        last_called = now
        return ports

    def _api_eee(self):
        global state, machine_config
        return [
            {
                "port": i,
                "isSFP": machine_config["is_sfp"][i] == 1,
                "advertised": ["2.5G", "1G", "100M"],
                "linkPartner": ["2.5G", "1G", "100M"],
                "active": int(i % 2 == 1),
            }
            for i in range(1, PORTS + 1)
        ]

    def _api_bandwidth(self):
        ports = []
        for i in range(1, PORTS + 1):
            ingress_limited = i % 2 == 1
            egress_limited = i % 4 != 0
            ports.append({
                "port": i,
                "iLimited": (ingress_limited),
                "iAction": "fc" if ingress_limited else "drop",
                "iBW": f"0x{0x100 if ingress_limited else 0xfffff:08x}",
                "eLimited": (egress_limited),
                "eBW": f"0x{0x1000 if egress_limited else 0xfffff:08x}",
            })
        return ports

    def _api_mirror(self):
        return {
            "mirrorPort": 2,
            "enabled": True,
            "mirror_rx": [6,5],
            "mirror_tx": [6,4]
        }

    def _api_lacp(self):
        global state

        return {
            "on": state["lacp_enabled"],
            "lags": state["lacp"],
            "ports": state["lacp_ports"]
        }

    def _api_lag(self):
        global state

        return {
            "lags": state["lags"],
            "ports": state["lacp_ports"]
            }

    def _api_lldp(self):
        return {
            "on": True,
            "portStatus": [
                {
                    "port": i,
                    "name": "",
                    "permitted": True,
                }
                for i in range(1, PORTS + 1)
            ],
        }

    def _api_counters(self):
        return [f"0x{0x1234 + i:016x}" for i in range(N_COUNTERS)]

    def _api_vlanlist(self):
        return {"mgmt": state["mgmt_vlan"], "vlan": [
            {"id": vid, "name": vlan["name"],
             "untagged_members": vlan["untagged_members"],
             "tagged_members": vlan["tagged_members"]}
            for vid, vlan in sorted(state["vlans"].items())
        ]}

    def _api_vlan(self, query):
        vid = int(query["vid"][0])
        return {**state["vlans"][vid],
                "pvid": [p for p, current in state["pvid"].items() if current == vid]}

    def _api_l2(self,query):
        idx = self._int_param(query, "idx")
        entries = sorted(l2_entries, key=lambda entry: entry["idx"])
        start = next(
            (n for n, entry in enumerate(entries) if entry["idx"] >= idx),
            len(entries),
        )
        result = []
        for entry in entries[start:start + L2_MAX_TRANSFER]:
            result.append({
                "mac": entry["mac"],
                "vlan": entry["vlan"],
                "type": "l" if entry.get("type") == "l" else "s",
                "port": entry["port"],
                "idx": f"{entry['idx']:04x}",
            })
        return result

    def _api_cmd_log(self):
        global state
        text = "\n".join(state["cmd_history"])
        if state["cmd_history"]:
            text += "\n"
        return text.encode("utf-8"), "text/plain"


    def _api_isolation(self):
        global state
        return [
                {
                    "port": i,
                    "allow": (
                                [ 5, 0 ] if i == 4 else
                                [ x for x in range(1, PORTS + 1) ]
                            )
                }
                for i in range(1, PORTS + 1)
            ]

    def _api_information(self):
        return {
            "ip_address":"192.168.10.10",
            "ip_gateway":"192.168.2.22",
            "ip_netmask":"255.255.255.0",
            "ip_source":"static",
            "mac_address":"1c:2a:a3:23:00:02",
            "sw_ver":"0.1-sim",
            "uptime":f"0x{int(time.time()) - started:08x}",
            "ntp_enabled":True,
            "ntp_address":"0.0.0.0",
            "current_time":None,
            "hw_ver":machine_config["friendly_name"],
            "flash_size":"2 MB",
            "pcb_ver":machine_config["pcb"]
        }

    def _api_debug(self):
        global state
        return {
            "state": state
        }

def loadMachineConfig(selector):
    global machine_config, PORTS, tx_g, rx_g, tx_b, rx_b
    machine_config = machine_profile(selector)
    state.pop("sys_led", None)
    ports = machine_config["phys_to_log_port"]
    PORTS = len(ports)
    panel = list(range(1, PORTS + 1))
    state["vlans"] = {1: dict(name="", tagged_members=[], untagged_members=panel),
                      64: dict(name="sixtyFour", tagged_members=panel[:2], untagged_members=[])}
    state["pvid"] = dict.fromkeys(panel, 1)
    state["mgmt_vlan"] = 1
    # The example aggregate uses ports 5 and 6, absent on smaller switches.
    pair = [5, 6] if PORTS >= 6 else []
    state["lags"][1].update(members=pair.copy(), active_members=pair[1:], valid=int(bool(pair)))
    state["lacp"][1].update(cfg=pair.copy(), members=pair[:1], aggValid=int(bool(pair)))
    tx_g = [0] * PORTS
    rx_g = [0] * PORTS
    tx_b = [0] * PORTS
    rx_b = [0] * PORTS
    vprint(machine_config)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()

    parser.add_argument("--machine", default=DEFAULT_MACHINE, help="MACHINE target or PCB source/header path")
    parser.add_argument("--port", default=8081, type=int, help="port to bind to (default 8081)")
    parser.add_argument("--bindaddr", default="127.0.0.1", help="address to bind (default 127.0.0.1)")
    parser.add_argument("--verbose", action="store_true", help="enable verbose output")

    args = parser.parse_args()

    if(args.verbose):
        VERBOSE = True

    try:
        loadMachineConfig(args.machine)
    except (ValueError, OSError) as exc:
        parser.error(str(exc))

    HOST = args.bindaddr
    PORT = args.port

    print(f"Serving {ROOT} on http://{HOST}:{PORT}")
    try:
        server = ThreadingHTTPServer((HOST, PORT), Handler)
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nExiting")    # Ctrl-C stops the script without a traceback
    finally:
        server.server_close()
