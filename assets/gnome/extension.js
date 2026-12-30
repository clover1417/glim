import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';
import Meta from 'gi://Meta';
import Shell from 'gi://Shell';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';

const PATH = '/org/glim/Desktop';
const API = 'org.glim.Desktop';
const READER = 'org.glim.Reader';
const PROTOCOL = `<node><interface name="${API}">
    <method name="Open"><arg type="i" direction="in"/><arg type="i" direction="out"/></method>
    <method name="Grab"><arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="b" direction="out"/></method>
    <method name="Drop"><arg type="s" direction="in"/></method>
    <method name="Window"><arg type="s" direction="in"/><arg type="(iiii)" direction="in"/><arg type="ay" direction="out"/></method>
    <method name="Screen"><arg type="s" direction="in"/><arg type="ay" direction="out"/></method>
</interface></node>`;
const VERSION = 2;
// GNOME 46 does not tell when a key is let go.
const RELEASES = GObject.signal_lookup('accelerator-deactivated', Meta.Display) !== 0;
const RESTING = 25, LOOKING = 8, AWAY = 2000;
const {MOD1_MASK, CONTROL_MASK, SHIFT_MASK, MOD4_MASK, SUPER_MASK} = Clutter.ModifierType;
const HOLDING = MOD1_MASK | CONTROL_MASK | SHIFT_MASK | SUPER_MASK;

export default class Glim extends Extension {
    enable() {
        this._grabs = new Map();
        this._bus = Gio.DBusExportedObject.wrapJSObject(PROTOCOL, this);
        this._bus.export(Gio.DBus.session, PATH);
        // Only the program that owns this name is answered, and nothing runs without it.
        this._name = Gio.bus_watch_name(Gio.BusType.SESSION, READER, Gio.BusNameWatcherFlags.NONE,
            (_bus, _name, owner) => {
                this._owner = owner;
                this._emit('Ready', '()', []);
            }, () => this._close());
    }

    disable() {
        this._close();
        Gio.bus_unwatch_name(this._name);
        this._bus.unexport();
        this._bus = null;
    }

    _close() {
        this._owner = null;
        this._rest();
        global.display.disconnectObject(this);
        global.workspace_manager.disconnectObject(this);
        for (const name of [...this._grabs.keys()])
            this._release(name);
    }

    _allowed(invocation) {
        if (this._owner && invocation.get_sender() === this._owner)
            return true;
        invocation.return_dbus_error('org.freedesktop.DBus.Error.AccessDenied', 'Only Glim is answered');
        return false;
    }

    _emit(signal, type, values) {
        if (this._owner)
            Gio.DBus.session.emit_signal(this._owner, PATH, API, signal, new GLib.Variant(type, values));
    }

    OpenAsync([version], invocation) {
        if (!this._allowed(invocation))
            return;
        invocation.return_value(new GLib.Variant('(i)', [VERSION]));
        if (version !== VERSION)
            return;
        this._told = '';
        this._held = 0;
        this._place = '';
        global.display.disconnectObject(this);
        global.workspace_manager.disconnectObject(this);
        global.display.connectObject(
            'notify::focus-window', () => this._tell(),
            'accelerator-activated', (_display, action) => this._pressed(action, true), this);
        if (RELEASES) {
            global.display.connectObject(
                'accelerator-deactivated', (_display, action) => this._pressed(action, false), this);
        }
        global.workspace_manager.connectObject('active-workspace-changed', () => this._tell(), this);
        this._tell();
        this._watch();
    }

    // The shell does not announce modifier keys. They are looked at while the person is active.
    _watch() {
        this._rest();
        const step = () => {
            const [x, y, mask] = global.get_pointer();
            const held = (mask & MOD1_MASK ? 1 : 0) | (mask & CONTROL_MASK ? 2 : 0) |
                (mask & SHIFT_MASK ? 4 : 0) | (mask & (MOD4_MASK | SUPER_MASK) ? 8 : 0);
            const place = `${x} ${y}`;
            if (held !== this._held || (held && place !== this._place)) {
                if (held && !this._held)
                    this._tell();
                if (!RELEASES && this._down && (this._held & ~held))
                    this._pressed(this._down, false);
                this._held = held;
                this._place = place;
                this._emit('Keys', '(iii)', [held, x, y]);
            }
            const monitor = global.backend.get_core_idle_monitor();
            if (!held && monitor.get_idletime() > AWAY) {
                this._timer = 0;
                this._active = monitor.add_user_active_watch(() => {
                    this._active = 0;
                    this._watch();
                });
            } else
                this._timer = GLib.timeout_add(GLib.PRIORITY_DEFAULT, held ? LOOKING : RESTING, step);
            return GLib.SOURCE_REMOVE;
        };
        step();
    }

    _rest() {
        if (this._timer)
            GLib.source_remove(this._timer);
        if (this._active)
            global.backend.get_core_idle_monitor().remove_watch(this._active);
        this._timer = this._active = 0;
    }

    _tell() {
        const workspace = global.workspace_manager.get_active_workspace();
        const list = r => [r.x, r.y, r.width, r.height];
        // The overview shows the windows at other places.
        const actors = Main.overview.visible ? [] : global.get_window_actors();
        const windows = actors.map(actor => actor.meta_window)
            .filter(w => w && !w.minimized && w.located_on_workspace(workspace) &&
                !(w.is_override_redirect() && w.get_wm_class()?.toLowerCase() === 'glim'))
            .map(w => ({
                id: `${w.get_id()}`, name: w.get_wm_class() ?? '', pid: w.get_pid(),
                frame: list(w.get_frame_rect()), buffer: list(w.get_buffer_rect()), focused: w.has_focus(),
                scale: global.display.get_monitor_scale(Math.max(0, w.get_monitor())),
            }));
        const text = JSON.stringify({windows, area: [0, 0, global.screen_width, global.screen_height]});
        if (text !== this._told) {
            this._told = text;
            this._emit('Windows', '(s)', [text]);
        }
    }

    _pressed(action, down) {
        this._down = down ? action : 0;
        for (const [name, grab] of this._grabs) {
            if (grab.action === action)
                this._emit('Pressed', '(sb)', [name, down]);
        }
    }

    GrabAsync([name, keys], invocation) {
        if (!this._allowed(invocation))
            return;
        this._release(name);
        const action = global.display.grab_accelerator(keys, Meta.KeyBindingFlags.IGNORE_AUTOREPEAT);
        if (action !== Meta.KeyBindingAction.NONE) {
            Main.wm.allowKeybinding(Meta.external_binding_name_for_action(action), Shell.ActionMode.ALL);
            this._grabs.set(name, {action});
        } else {
            // GNOME resizes windows with Alt+F8. Such a key works for Glim while Glim runs.
            const settings = new Gio.Settings({schema_id: 'org.gnome.desktop.wm.keybindings'});
            const taken = settings.settings_schema.list_keys().find(key => {
                const value = settings.get_value(key);
                return value.get_type_string() === 'as' && value.deepUnpack().includes(keys);
            });
            if (taken) {
                const press = () => this._emit('Pressed', '(sb)', [name, true]);
                Main.wm.setCustomKeybindingHandler(taken, Shell.ActionMode.NORMAL, press);
                // GNOME leaves the keys that change a window alone while no window has the keyboard.
                const unfocused = global.stage.connect('key-press-event', (_stage, event) => {
                    if (Meta.accelerator_name(event.get_state() & HOLDING, event.get_key_symbol()) !== keys)
                        return Clutter.EVENT_PROPAGATE;
                    if (!(event.get_flags() & Clutter.EventFlags.FLAG_REPEATED))
                        press();
                    return Clutter.EVENT_STOP;
                });
                this._grabs.set(name, {taken, unfocused});
            }
        }
        invocation.return_value(new GLib.Variant('(b)', [this._grabs.has(name)]));
    }

    DropAsync([name], invocation) {
        if (!this._allowed(invocation))
            return;
        this._release(name);
        invocation.return_value(null);
    }

    _release(name) {
        const grab = this._grabs.get(name);
        if (grab?.action)
            global.display.ungrab_accelerator(grab.action);
        else if (grab?.taken) {
            Meta.keybindings_set_custom_handler(grab.taken, null);
            global.stage.disconnect(grab.unfocused);
        }
        this._grabs.delete(name);
    }

    async _send(invocation, paint) {
        try {
            const stream = Gio.MemoryOutputStream.new_resizable();
            await paint(stream);
            stream.close(null);
            const bytes = GLib.Variant.new_from_bytes(new GLib.VariantType('ay'), stream.steal_as_bytes(), true);
            invocation.return_value(GLib.Variant.new_tuple([bytes]));
        } catch (error) {
            invocation.return_dbus_error('org.glim.Error', `${error.message}`);
        }
    }

    WindowAsync([id, [x, y, width, height]], invocation) {
        if (!this._allowed(invocation))
            return;
        this._send(invocation, async stream => {
            const actor = global.get_window_actors().find(a => `${a.meta_window?.get_id()}` === id);
            const frame = actor.meta_window.get_frame_rect(), buffer = actor.meta_window.get_buffer_rect();
            const texture = actor.paint_to_content(null).get_texture();
            const across = texture.get_width() / buffer.width, down = texture.get_height() / buffer.height;
            await Shell.Screenshot.composite_to_stream(texture,
                Math.round((x + frame.x - buffer.x) * across), Math.round((y + frame.y - buffer.y) * down),
                Math.round(width * across), Math.round(height * down), 1, null, 0, 0, 1, stream);
        });
    }

    ScreenAsync([connector], invocation) {
        if (!this._allowed(invocation))
            return;
        this._send(invocation, async stream => {
            const index = global.backend.get_monitor_manager().get_monitor_for_connector(connector);
            const {x, y, width, height} = Main.layoutManager.monitors[index] ?? Main.layoutManager.primaryMonitor;
            await new Shell.Screenshot().screenshot_area(x, y, width, height, stream);
        });
    }
}
