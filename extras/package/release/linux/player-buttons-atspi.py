#!/usr/bin/python3 -I
# SPDX-License-Identifier: GPL-2.0-or-later
# player-buttons-atspi.py <pid> <list|press|dismiss> [name]
# Reaches the player's buttons through AT-SPI.
import sys, time, gi
gi.require_version('Atspi', '2.0')
from gi.repository import Atspi
pid, action = int(sys.argv[1]), sys.argv[2]
name = sys.argv[3] if len(sys.argv) > 3 else ''
R = Atspi.Role
BUTTONS = {R.PUSH_BUTTON, R.TOGGLE_BUTTON, R.BUTTON} if hasattr(R, 'BUTTON') else {R.PUSH_BUTTON, R.TOGGLE_BUTTON}
POPUPS = {R.MENU, R.POPUP_MENU, R.LIST_BOX, R.DIALOG}

def app():
    d = Atspi.get_desktop(0)
    for i in range(d.get_child_count()):
        a = d.get_child_at_index(i)
        try:
            if a and a.get_process_id() == pid:
                return a
        except Exception:
            pass

def walk(o, depth=0):
    if o is None or depth > 60:
        return
    yield o
    try:
        n = o.get_child_count()
    except Exception:
        return
    for i in range(n):
        try:
            yield from walk(o.get_child_at_index(i), depth + 1)
        except Exception:
            pass

def state(o, s):
    try:
        return o.get_state_set().contains(s)
    except Exception:
        return False

def buttons(a):
    for o in walk(a):
        try:
            if o.get_role() in BUTTONS and o.get_name() and state(o, Atspi.StateType.ENABLED):  # like the Windows helper: enabled, shown or not
                yield o
        except Exception:
            pass

a = None
for _ in range(20):
    a = app()
    if a:
        break
    time.sleep(0.5)
if not a:
    sys.exit(3)
if action == 'list':
    seen = []
    for b in buttons(a):
        if b.get_name() not in seen:
            seen.append(b.get_name())
    print('\n'.join(seen))
elif action == 'press':
    for b in buttons(a):
        if b.get_name() == name:
            act = b.get_action_iface()
            if act and act.get_n_actions() > 0:
                act.do_action(0)
                time.sleep(1.2)
                print('pressed')
                break
    else:
        print('missing')
elif action == 'dismiss':
    # Close open pop-ups: press Escape through the keyboard of the session.
    for o in walk(a):
        try:
            if o.get_role() in POPUPS and state(o, Atspi.StateType.SHOWING):
                Atspi.generate_keyboard_event(9, None, Atspi.KeySynthType.PRESSRELEASE)
                time.sleep(0.3)
                break
        except Exception:
            pass
