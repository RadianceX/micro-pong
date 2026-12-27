#!/usr/bin/env python3
# Copyright (C) 2026 RadianceX
# SPDX-License-Identifier: 0BSD
"""The PC as the second player over real Bluetooth LE (BlueZ, Linux).

    pc_peer.py wait     advertise as PONG-PC and wait for the board to pick us (PC: GATT server)
    pc_peer.py invite   find the board and pick it (PC: GATT client)

Options: --no (answer NO instead of YES), --pause N (pause N seconds into the match),
--drop N (cut the link N seconds into the match),
--seconds N (default 120).
The game logic is the board's own code, compiled for the PC (peer_shim.c). Prints one line per
change. Needs python3-dbus, python3-gi and a C compiler. It changes no adapter settings and never
pairs; the board's entry is removed from BlueZ's device cache on exit.
"""
import argparse
import ctypes
import os
import subprocess
import sys
import time

import dbus
import dbus.mainloop.glib
import dbus.service
from gi.repository import GLib

HERE = os.path.dirname(os.path.abspath(__file__))
ADAPTER = "/org/bluez/hci0"
SERVICE = "8f1d0001-6d69-6372-6f50-6f6e67000001"
PACKET = "8f1d0001-6d69-6372-6f50-6f6e67000002"
COMPANY, MAGIC, VERSION = 0xFFFF, b"uPNG", 2
PROPS = "org.freedesktop.DBus.Properties"
OBJECTS = "org.freedesktop.DBus.ObjectManager"
DEVICE, CHAR = "org.bluez.Device1", "org.bluez.GattCharacteristic1"
EV_PEER, EV_CONNECTED, EV_FAILED, EV_DISCONNECTED, EV_PACKET = range(5)
SCREENS = ["MENU", "DIFFICULTY", "PAIRING", "CONFIRM", "GAME"]
PHASES = ["SERVE", "PLAY", "OVER"]


def say(*words):
    print("PC", *words, flush=True)


def build():
    out = os.path.join(HERE, "build", "peer.so")
    game = os.path.join(HERE, "..", "..", "game")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    sources = [os.path.join(game, f) for f in os.listdir(game) if f.endswith(".c")]
    subprocess.check_call(["cc", "-std=c11", "-O1", "-Wall", "-shared", "-fPIC", "-I", game, "-o", out,
                           os.path.join(HERE, "peer_shim.c"), *sources])
    lib = ctypes.CDLL(out)
    lib.peer_opponent.restype = lib.peer_notice.restype = ctypes.c_char_p
    return lib


def address(text):
    return bytes(int(x, 16) for x in text.split(":"))


class Advertisement(dbus.service.Object):
    @dbus.service.method(PROPS, in_signature="s", out_signature="a{sv}")
    def GetAll(self, _interface):
        data = dbus.Array(MAGIC + bytes([VERSION]), signature="y")
        return {"Type": "peripheral", "LocalName": "PONG-PC",
                "ManufacturerData": dbus.Dictionary({dbus.UInt16(COMPANY): data}, signature="qv")}

    @dbus.service.method("org.bluez.LEAdvertisement1")
    def Release(self):
        pass


class Application(dbus.service.Object):
    @dbus.service.method(OBJECTS, out_signature="a{oa{sa{sv}}}")
    def GetManagedObjects(self):
        return {"/pong/service": {"org.bluez.GattService1": {"UUID": SERVICE, "Primary": True}},
                "/pong/service/char": {CHAR: {
                    "UUID": PACKET, "Service": dbus.ObjectPath("/pong/service"),
                    "Flags": ["write-without-response", "write", "notify"]}}}


class PacketChar(dbus.service.Object):
    def __init__(self, bus, path, peer):
        super().__init__(bus, path)
        self.peer = peer

    @dbus.service.method(CHAR, in_signature="aya{sv}")
    def WriteValue(self, value, _options):
        self.peer.received(bytes(value))

    @dbus.service.method(CHAR)
    def StartNotify(self):
        self.peer.connected(False)

    @dbus.service.method(CHAR)
    def StopNotify(self):
        pass

    @dbus.service.signal(PROPS, signature="sa{sv}as")
    def PropertiesChanged(self, interface, changed, invalidated):
        pass


class Peer:
    def __init__(self, bus, lib, invite, accept, pause, drop):
        self.bus, self.lib, self.invite = bus, lib, invite
        self.adapter = bus.get_object("org.bluez", ADAPTER)
        own = str(self.adapter.Get("org.bluez.Adapter1", "Address", dbus_interface=PROPS))
        self.start = time.monotonic()
        self.device = None      # D-Bus path of the board
        self.present = False    # BlueZ forgets unpaired devices some time after a disconnect
        self.dial_after = 0.0  # BlueZ mishandles Connect() right after a disconnect
        self.open = False
        self.dialing = False
        self.remote_char = None
        self.scanning = self.advertising = False
        self.sent = self.got = 0
        self.last = None
        self.drop = drop        # seconds into the match, 0: never
        self.playing_since = None
        lib.peer_init(address(own), b"PONG-PC", invite, accept, pause * 1000, 0)
        bus.add_signal_receiver(self.added, "InterfacesAdded", OBJECTS)
        bus.add_signal_receiver(self.removed, "InterfacesRemoved", OBJECTS)
        bus.add_signal_receiver(self.changed, "PropertiesChanged", PROPS, path_keyword="path")
        self.char = PacketChar(bus, "/pong/service/char", self)
        self.app = Application(bus, "/pong")
        self.advert = Advertisement(bus, "/pong/adv")
        if not invite:
            self.adapter.RegisterApplication("/pong", {}, dbus_interface="org.bluez.GattManager1",
                                             reply_handler=lambda: say("GATT service registered"),
                                             error_handler=lambda e: say("ERROR", e))

    def now(self):
        return int((time.monotonic() - self.start) * 1000)

    def event(self, kind, addr=None, name=None, rssi=0, initiator=0, data=None):
        self.lib.peer_event(kind, addr, name, rssi, initiator, data, len(data or b""))

    # ---- what BlueZ reports

    def added(self, path, interfaces):
        if DEVICE in interfaces:
            self.link_state(path, interfaces[DEVICE])
            self.advert_seen(path, interfaces[DEVICE])

    def removed(self, path, _interfaces):
        if path == self.device:
            self.present = False

    def changed(self, interface, changed, _invalidated, path=None):
        if interface == DEVICE and str(path).startswith(ADAPTER):
            if "RSSI" in changed or "ManufacturerData" in changed:
                properties = self.bus.get_object("org.bluez", path).GetAll(DEVICE, dbus_interface=PROPS)
                self.advert_seen(path, properties)
            self.link_state(path, changed)
            if changed.get("ServicesResolved") and path == self.device and self.dialing:
                self.resolved()
            if "Connected" in changed and not changed["Connected"] and path == self.device:
                self.closed()
        elif interface == CHAR and path == self.remote_char and "Value" in changed:
            self.received(bytes(changed["Value"]))

    def link_state(self, path, properties):
        if properties.get("Connected") and not self.invite and "/dev_00_A0_50_" in path:
            self.device = path

    def advert_seen(self, path, properties):
        data = properties.get("ManufacturerData", {}).get(COMPANY)
        if data is None or bytes(data) != MAGIC + bytes([VERSION]) or "RSSI" not in properties:
            return
        if self.device != path:
            say("found", properties["Address"], properties.get("Name"), "rssi", properties["RSSI"])
        self.device, self.present = path, True
        self.event(EV_PEER, address(properties["Address"]), str(properties.get("Name", "?")).encode(),
                   int(properties["RSSI"]))

    def resolved(self):
        objects = dbus.Interface(self.bus.get_object("org.bluez", "/"), OBJECTS).GetManagedObjects()
        for path, interfaces in objects.items():
            if path.startswith(self.device) and interfaces.get(CHAR, {}).get("UUID") == PACKET:
                self.remote_char = path
                self.bus.get_object("org.bluez", path).StartNotify(
                    dbus_interface=CHAR, reply_handler=lambda: self.connected(True),
                    error_handler=self.dial_failed)

    def dial_failed(self, error):
        say("connect failed:", error)
        self.dialing = False
        self.lib.peer_event(EV_FAILED, None, None, 0, 0, None, 0)

    def connected(self, initiator):
        self.dialing, self.open = False, True
        say("connected, we are", "central" if initiator else "peripheral")
        self.event(EV_CONNECTED, address(self.device[-17:].replace("_", ":")), initiator=int(initiator))

    def closed(self):
        if self.open:
            say("disconnected")
            self.open = False
            self.dial_after = time.monotonic() + 1.5
            self.remote_char = None
            self.event(EV_DISCONNECTED)

    def received(self, data):
        self.got += 1
        self.event(EV_PACKET, data=data)

    # ---- what the game wants

    def send(self, data):
        self.sent += 1
        value = dbus.Array(data, signature="y")
        if self.remote_char:
            self.bus.get_object("org.bluez", self.remote_char).WriteValue(
                value, {"type": "command"}, dbus_interface=CHAR,
                reply_handler=lambda: None, error_handler=lambda e: say("write:", e))
        else:
            self.char.PropertiesChanged(CHAR, {"Value": value}, [])

    def radio(self, on):
        nothing = {"reply_handler": lambda: None, "error_handler": lambda e: say("radio:", e)}
        if self.invite and on != self.scanning:
            self.scanning = on
            if on:
                self.adapter.SetDiscoveryFilter({"Transport": "le", "DuplicateData": True},
                                                dbus_interface="org.bluez.Adapter1")
                self.adapter.StartDiscovery(dbus_interface="org.bluez.Adapter1", **nothing)
            else:
                self.adapter.StopDiscovery(dbus_interface="org.bluez.Adapter1", **nothing)
        if not self.invite and on != self.advertising:
            self.advertising = on
            manager = dbus.Interface(self.adapter, "org.bluez.LEAdvertisingManager1")
            if on:
                manager.RegisterAdvertisement("/pong/adv", {}, **nothing)
            else:
                manager.UnregisterAdvertisement("/pong/adv", **nothing)

    def tick(self):
        lib = self.lib
        lib.peer_tick(self.now())
        # Dialing a device that BlueZ has forgotten starts with finding it again.
        search = self.invite and lib.peer_dialing() and not self.present and not self.open
        self.radio(bool(lib.peer_discovering() or search))
        if lib.peer_dialing() and not self.dialing and not self.open and self.present and \
                time.monotonic() > self.dial_after:
            self.dialing = True
            self.bus.get_object("org.bluez", self.device).Connect(
                dbus_interface=DEVICE, reply_handler=lambda: None, error_handler=self.dial_failed)
        packet = ctypes.create_string_buffer(20)
        while (length := lib.peer_take_packet(packet)) > 0:
            if self.open:
                self.send(packet.raw[:length])
        if lib.peer_take_hangup():
            self.hang_up()
        if SCREENS[lib.peer_screen()] == "GAME":
            self.playing_since = self.playing_since or time.monotonic()
            if self.drop and self.open and time.monotonic() - self.playing_since > self.drop:
                self.drop = 0
                say("cutting the link")
                self.disconnect()
        state = (SCREENS[lib.peer_screen()], lib.peer_side(), PHASES[lib.peer_phase()],
                 lib.peer_score(0), lib.peer_score(1), lib.peer_paused(),
                 lib.peer_reconnecting())
        if state != self.last:
            self.last = state
            say("screen=%s side=%d phase=%s score=%d:%d paused=%d reconnecting=%d" % state,
                "paddles=%d,%d" % (lib.peer_paddle(0), lib.peer_paddle(1)),
                "opponent=" + lib.peer_opponent().decode(), "sent=%d got=%d" % (self.sent, self.got),
                "notice='%s'" % lib.peer_notice().decode())
        return True

    def hang_up(self):
        self.open = self.dialing = False
        self.remote_char = None
        self.disconnect()

    def disconnect(self):
        """Close the radio link; the game is told only if it did not ask for it."""
        if self.device:
            self.bus.get_object("org.bluez", self.device).Disconnect(
                dbus_interface=DEVICE, reply_handler=lambda: None, error_handler=lambda e: None)

    def forget(self):
        if self.device:
            try:
                self.adapter.RemoveDevice(self.device, dbus_interface="org.bluez.Adapter1")
            except dbus.DBusException:
                pass


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument("mode", choices=["wait", "invite"])
    parser.add_argument("--no", action="store_true")
    parser.add_argument("--pause", type=int, default=0)
    parser.add_argument("--drop", type=int, default=0)
    parser.add_argument("--seconds", type=int, default=120)
    args = parser.parse_args()

    dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
    peer = Peer(dbus.SystemBus(), build(), args.mode == "invite", not args.no, args.pause, args.drop)
    loop = GLib.MainLoop()
    GLib.timeout_add(10, peer.tick)
    GLib.timeout_add_seconds(args.seconds, loop.quit)
    try:
        loop.run()
    except KeyboardInterrupt:
        pass
    peer.forget()


if __name__ == "__main__":
    sys.exit(main())
