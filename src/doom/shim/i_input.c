/* i_input.c — map openfpgaOS buttons to chocolate-doom events.
 *
 * Button mapping:
 *   D-pad        -> arrow keys
 *   A            -> ENTER  (menu confirm)
 *   B            -> hold run; tap/release within 500 ms for use/open
 *   X / Y        -> next / previous weapon
 *   L1 / R1      -> strafe left / right
 *   L2 / R2      -> use/open / fire
 *   START        -> ESC
 *   SELECT       -> TAB (map)
 *   Left stick   -> move forward/back + strafe left/right
 *   Right stick  -> analog turn
 *   Dock mouse   -> turn + fire/strafe (see I_ReadMouse)
 *
 * Axis response follows the Quake port (in_of.c): movement axes get a
 * 50/50 linear+squared blend on the dock pad and stay linear (1:1) on
 * a SNAC PSX-Analog pad; turn additionally gets a squared curve to
 * keep the centre calm for fine aiming.  The dock turn gain is 0.6x
 * versus 1.0x for SNAC, putting docked full-tilt turn at ~148 deg/s —
 * between Quake's docked look (112) and Doom's keyboard run-turn
 * (246, which SNAC full tilt reaches). */

#include "of.h"
#include "d_event.h"
#include "doomkeys.h"
#include "i_input.h"
#include "i_joystick.h"
#include "m_config.h"
#include "m_controls.h"
#include "doomtype.h"
#include "doomstat.h"
#include "m_fixed.h"
#if defined(OF_HERETIC) || defined(OF_HEXEN)
#include "m_menu.h"   /* control_scheme + CONTROL_SCHEME_* (DEFAULT / DISCO) */
#endif

#include <string.h>

#define B_TAP_USE_MS       500
#define TAP_USE_HOLD_MS    80
#define KEY_TAP_USE        ' '
#define KEY_POCKET_FIRE    KEY_RCTRL
#define KEY_HOLD_RUN       KEY_RSHIFT
#define KEY_MENU_BACK      KEY_BACKSPACE
#define STICK_DEADZONE     (16 * 256)
#define STICK_FULL_SCALE   32640
#define STICK_INACTIVE     ((int16_t) 0x8000)
#define DOCK_TURN_AXIS_GAIN_NUM 3
#define DOCK_TURN_AXIS_GAIN_DEN 5
#define SNAC_STRAFE_AXIS_GAIN_NUM 5
#define SNAC_STRAFE_AXIS_GAIN_DEN 4
#define STICK_MENU_THRESH  (FRACUNIT / 2)

static uint32_t prev_buttons;
static int pad_analog_seen;
static int b_mode;
static int b_tap_use_allowed;
static unsigned int b_press_ms;
static int tap_use_held;
static unsigned int tap_use_release_ms;

typedef struct { uint32_t mask; int key; } btn_map_t;
static const btn_map_t BTN_MAP[] = {
    { OF_BTN_UP,     KEY_UPARROW    },
    { OF_BTN_DOWN,   KEY_DOWNARROW  },
    { OF_BTN_LEFT,   KEY_LEFTARROW  },
    { OF_BTN_RIGHT,  KEY_RIGHTARROW },
    { OF_BTN_A,      KEY_ENTER      },
    { OF_BTN_X,      ']'            },
    { OF_BTN_Y,      '['            },
    { OF_BTN_L1,     ','            },
    { OF_BTN_R1,     '.'            },
    { OF_BTN_L2,     KEY_TAP_USE    },
    { OF_BTN_R2,     KEY_POCKET_FIRE },
    { OF_BTN_START,  KEY_ESCAPE     },
    { OF_BTN_SELECT, KEY_TAB        },
};

static void post_key(int key, int down)
{
    event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = down ? ev_keydown : ev_keyup;
    ev.data1 = key;
    if (down && key >= 32 && key < 127) { ev.data2 = key; ev.data3 = key; }
    D_PostEvent(&ev);
}

static int abs_int(int v)
{
    return v < 0 ? -v : v;
}

static int normalize_axis(int16_t axis)
{
    int v = axis;
    int sign;
    int mag;
    int out;

    if (v > -STICK_DEADZONE && v < STICK_DEADZONE)
    {
        return 0;
    }

    sign = v < 0 ? -1 : 1;
    mag = abs_int(v);

    if (mag > STICK_FULL_SCALE)
    {
        mag = STICK_FULL_SCALE;
    }

    out = (int) (((int64_t) mag * FRACUNIT + STICK_FULL_SCALE / 2)
               / STICK_FULL_SCALE);

    return sign * out;
}

static int scale_axis(int value, int numerator, int denominator)
{
    int sign;
    int mag;
    int out;

    if (value == 0)
    {
        return 0;
    }

    sign = value < 0 ? -1 : 1;
    mag = abs_int(value);
    out = (mag * numerator + denominator / 2) / denominator;

    if (out > FRACUNIT)
    {
        out = FRACUNIT;
    }

    return sign * out;
}

static int axis_live(int16_t axis)
{
    return axis != 0 && axis != STICK_INACTIVE;
}

/* SNAC / digital-pad guard, same scheme as the Quake port: a digital
 * pad's undriven joy fields reach us pinned at 0x8000 every poll, so
 * axes are zeroed until one of them produces a value only a live,
 * centred-at-rest stick can produce.  Crucially, 0x8000 is ONLY used
 * for latching — once a real stick has been seen it must pass through
 * untouched, because the OS maps the APF's unsigned axis bytes as
 * (raw - 128) * 256, which makes full left/up deflection exactly
 * -32768 (0x8000).  Zeroing it per-poll cut every axis dead at full
 * tilt (e.g. the right stick could strafe right but never left). */
static void filter_inactive_analog_axes(of_input_state_t *s)
{
    if (pad_analog_seen)
    {
        return;
    }

    if (axis_live(s->joy_lx) || axis_live(s->joy_ly) ||
        axis_live(s->joy_rx) || axis_live(s->joy_ry))
    {
        pad_analog_seen = 1;
        return;
    }

    s->joy_lx = 0;
    s->joy_ly = 0;
    s->joy_rx = 0;
    s->joy_ry = 0;
}

static int snac_analog_p1(void)
{
    of_analogizer_state_t st;

    if (!of_analogizer_enabled())
    {
        return 0;
    }

    if (of_analogizer_state(&st) < 0 || !st.enabled)
    {
        return 0;
    }

    if (st.snac_type != 0x12 && st.snac_type != 0x13)
    {
        return 0;
    }

    if (st.snac_assignment == 0x40 || st.snac_assignment == 1)
    {
        return 0;
    }

    return 1;
}

/* Squared response for the turn axis keeps the centre calm for fine
 * aiming.  Applied to both pad types; the per-pad gain below sets the
 * rate. */
static int shape_turn_axis(int value)
{
    int sign;
    int mag;
    int curved;

    if (value == 0)
    {
        return 0;
    }

    sign = value < 0 ? -1 : 1;
    mag = abs_int(value);
    curved = (int)(((int64_t)mag * mag) / FRACUNIT);

    if (curved > FRACUNIT)
    {
        curved = FRACUNIT;
    }

    return sign * curved;
}

/* Softened response for the dock pad's movement axes: a 50/50 blend
 * of linear and squared, out = v*(FRACUNIT+|v|)/(2*FRACUNIT) — the
 * same curve as the Quake port's axis_curved().  Pure squared felt
 * sluggish mid-range; this keeps walking speeds reasonable (half
 * tilt -> ~37%) while still calming the centre, and full deflection
 * reaches full speed.  SNAC DualShock sticks stay linear (1:1). */
static int axis_move_curve(int value)
{
    int sign;
    int mag;
    int out;

    if (value == 0)
    {
        return 0;
    }

    sign = value < 0 ? -1 : 1;
    mag = abs_int(value);
    out = (int)(((int64_t)mag * (FRACUNIT + mag)) / (2 * FRACUNIT));

    if (out > FRACUNIT)
    {
        out = FRACUNIT;
    }

    return sign * out;
}

static uint32_t joystick_button_mask(int button, int pressed)
{
    if (!pressed || button < 0 || button >= MAX_VIRTUAL_BUTTONS)
    {
        return 0;
    }

    return 1u << button;
}

static unsigned stick_dir(int x, int y)
{
    unsigned dir = JOY_DIR_NONE;

    if (y <= -STICK_MENU_THRESH)
    {
        dir |= JOY_DIR_UP;
    }
    else if (y >= STICK_MENU_THRESH)
    {
        dir |= JOY_DIR_DOWN;
    }

    if (x <= -STICK_MENU_THRESH)
    {
        dir |= JOY_DIR_LEFT;
    }
    else if (x >= STICK_MENU_THRESH)
    {
        dir |= JOY_DIR_RIGHT;
    }

    return dir;
}

#if !defined(OF_HERETIC) && !defined(OF_HEXEN)
/* This event goes out on every poll, and Doom's menu takes each one as a new
 * press (Heretic and Hexen limit it with joywait): a short stick push ran several lines and a held trigger picked line
 * after line.  In a menu, pass a direction on when it changes and then at a
 * repeat rate, and pass a button on once per press. */
#define MENU_STICK_DELAY_MS  350
#define MENU_STICK_REPEAT_MS 120

static void limit_menu_repeat(event_t *ev)
{
    static int last_dirs, last_buttons;
    static uint32_t next_ms;
    int dirs = ev->data6;
    int buttons = ev->data1;
    uint32_t now = of_time_ms();

    if (!menuactive || dirs != last_dirs)
    {
        next_ms = now + MENU_STICK_DELAY_MS;
    }
    else if (dirs && (int32_t)(now - next_ms) >= 0)
    {
        next_ms = now + MENU_STICK_REPEAT_MS;
    }
    else if (menuactive)
    {
        ev->data6 = 0;
    }

    if (menuactive)
    {
        ev->data1 = buttons & ~last_buttons;
    }

    last_dirs = dirs;
    last_buttons = buttons;
}
#endif

static void post_joystick_axes(const of_input_state_t *s, uint32_t buttons)
{
    event_t ev;
    int lx = normalize_axis(s->joy_lx);
    int ly = normalize_axis(s->joy_ly);
    int rx = normalize_axis(s->joy_rx);
    int ry = normalize_axis(s->joy_ry);
    int snac = snac_analog_p1();
    int forward = ly;
    int strafe = lx;
    int turn;

    /* Movement axes: soften the dock pad's response; a SNAC
     * DualShock's pots already feel right at 1:1, except that they
     * rarely reach the byte rails, so strafe gets a 5/4 boost letting
     * ~80% deflection hit full speed (forward is fast enough that the
     * shortfall isn't felt there). */
    if (!snac)
    {
        forward = axis_move_curve(forward);
        strafe = axis_move_curve(strafe);
    }
    else
    {
        strafe = scale_axis(strafe, SNAC_STRAFE_AXIS_GAIN_NUM,
                            SNAC_STRAFE_AXIS_GAIN_DEN);
    }

    /* Turn: squared curve, then the dock pad runs at 0.6x, a SNAC
     * PSX-Analog pad at the full rate. */
    turn = scale_axis(shape_turn_axis(rx),
                      snac ? 1 : DOCK_TURN_AXIS_GAIN_NUM,
                      snac ? 1 : DOCK_TURN_AXIS_GAIN_DEN);

    memset(&ev, 0, sizeof(ev));
    ev.type = ev_joystick;
#if defined(OF_HERETIC) || defined(OF_HEXEN)
    if (control_scheme == CONTROL_SCHEME_DISCO)
    {
        /* DISCO: A = fire/confirm; B = back, but only while a menu is up. */
        ev.data1 = joystick_button_mask(joybfire, (buttons & OF_BTN_A) != 0)
                 | joystick_button_mask(joybuse,
                                        (buttons & OF_BTN_B) != 0 && menuactive);
    }
    else
    {
        /* DEFAULT: A and R2 = fire (menu confirm), L2 = use (menu back).
         * B's tap-use / hold-run / menu-back lives in update_b_button(). */
        ev.data1 = joystick_button_mask(joybfire,
                                        (buttons & (OF_BTN_A | OF_BTN_R2)) != 0)
                 | joystick_button_mask(joybuse, (buttons & OF_BTN_L2) != 0);
    }
#else
    ev.data1 = joystick_button_mask(joybuse, (buttons & OF_BTN_L2) != 0)
             | joystick_button_mask(joybfire, (buttons & OF_BTN_R2) != 0);
#endif
    ev.data2 = turn;
    ev.data3 = forward;
    ev.data4 = strafe;
    ev.data5 = 0;
    ev.data6 = stick_dir(lx, ly) << LSTICK_SHIFT
             | stick_dir(rx, ry) << RSTICK_SHIFT;
#if !defined(OF_HERETIC) && !defined(OF_HEXEN)
    limit_menu_repeat(&ev);
#endif
    D_PostEvent(&ev);
}

static void update_tap_use_release(void)
{
    if (tap_use_held && (int)(of_time_ms() - tap_use_release_ms) >= 0)
    {
        post_key(KEY_TAP_USE, 0);
        tap_use_held = 0;
    }
}

static void start_tap_use(void)
{
    if (!tap_use_held)
    {
        post_key(KEY_TAP_USE, 1);
        tap_use_held = 1;
    }

    tap_use_release_ms = of_time_ms() + TAP_USE_HOLD_MS;
}

static void cancel_tap_use(void)
{
    if (tap_use_held)
    {
        post_key(KEY_TAP_USE, 0);
        tap_use_held = 0;
    }
}

static void stop_b_mode(int mode, int allow_tap_use)
{
    unsigned int held_ms;

    switch (mode)
    {
        case 1:
            post_key(KEY_HOLD_RUN, 0);
            held_ms = of_time_ms() - b_press_ms;
            if (allow_tap_use && b_tap_use_allowed && held_ms < B_TAP_USE_MS)
            {
                start_tap_use();
            }
            break;

        case 2:
            post_key(KEY_MENU_BACK, 0);
            break;

        default:
            break;
    }
}

static void start_b_mode(int mode)
{
    switch (mode)
    {
        case 1:
            cancel_tap_use();
            b_press_ms = of_time_ms();
            post_key(KEY_HOLD_RUN, 1);
            break;

        case 2:
            cancel_tap_use();
            post_key(KEY_MENU_BACK, 1);
            break;

        default:
            break;
    }
}

static void update_b_button(uint32_t buttons)
{
    int desired_mode = 0;
    int old_mode;

    if (buttons & OF_BTN_B)
    {
        desired_mode = menuactive ? 2 : 1;
    }

    if (desired_mode == b_mode)
    {
        return;
    }

    old_mode = b_mode;
    stop_b_mode(b_mode, desired_mode == 0);
    b_mode = desired_mode;
    b_tap_use_allowed = desired_mode == 1 && old_mode == 0;
    start_b_mode(b_mode);
}

/* Called by the core (i_input.h declares these but has no impl for us). */
void I_StartTextInput(int x1, int y1, int x2, int y2)
{
    (void)x1; (void)y1; (void)x2; (void)y2;
}

void I_StopTextInput(void) { }

float mouse_acceleration = 2.0f;
int   mouse_threshold    = 10;

/* Dock mouse aims only: the pad still walks, so vertical motion would
 * fight the left stick.  Set "novert 0" in the cfg for the vanilla feel
 * (mouse forward/back moves the player). */
static int novert = 1;

void I_BindInputVariables(void)
{
    M_BindFloatVariable("mouse_acceleration", &mouse_acceleration);
    M_BindIntVariable("mouse_threshold",      &mouse_threshold);
    M_BindIntVariable("novert",               &novert);
}

/* ---- Dock mouse ------------------------------------------------------ */

static uint16_t mouse_buttons;

/* From caps v4 on the OS hands us decoded mouse counts; older firmware
 * passes the Pocket dock's packed sample pairs {a<<8 | b} through raw,
 * where the true delta is the sum of the two int8 halves. */
static int mouse_counts(int32_t v)
{
    static int raw_pairs = -1;

    if (raw_pairs < 0)
    {
        const struct of_capabilities *caps = of_get_caps();

        raw_pairs = caps != NULL
                 && caps->platform_id == OF_PLATFORM_POCKET
                 && (caps->version < 4
                  || !(caps->os_features & OF_OS_FEAT_MOUSE_COUNTS));
    }

    if (!raw_pairs)
    {
        return v;
    }

    return (int8_t)(v >> 8) + (int8_t)v;
}

/* chocolate-doom's acceleration curve: motion past the threshold is
 * scaled up, everything below it stays 1:1. */
static int accelerate_mouse(int val)
{
    if (val < 0)
    {
        return -accelerate_mouse(-val);
    }

    if (val > mouse_threshold)
    {
        return (int)((val - mouse_threshold) * mouse_acceleration
                     + mouse_threshold);
    }

    return val;
}

/* Post one ev_mouse per tic carrying the button mask (bit 0 left, 1
 * right, 2 middle — the mouseb_* defaults) plus the motion the firmware
 * accumulated since the last read.  That read is consuming, so this must
 * stay the only caller of of_input_mouse_state().  With no mouse plugged
 * in nothing is posted and input behaves exactly as before. */
void I_ReadMouse(void)
{
    of_mouse_state_t ms;
    event_t ev;
    int dx;
    int dy;

    of_input_mouse_state(&ms);

    if (!ms.present)
    {
        if (mouse_buttons != 0)   /* unplugged mid-click: release them */
        {
            mouse_buttons = 0;
            memset(&ev, 0, sizeof(ev));
            ev.type = ev_mouse;
            D_PostEvent(&ev);
        }

        return;
    }

    dx = mouse_counts(ms.dx);
    dy = mouse_counts(ms.dy);

    if (dx == 0 && dy == 0 && ms.buttons == mouse_buttons)
    {
        return;
    }

    mouse_buttons = ms.buttons;

    memset(&ev, 0, sizeof(ev));
    ev.type = ev_mouse;
    ev.data1 = mouse_buttons;
    ev.data2 = accelerate_mouse(dx);
    ev.data3 = novert ? 0 : -accelerate_mouse(dy);
    D_PostEvent(&ev);
}

/* ── Real keyboard: Pocket dock, or MiSTer USB via hps_keyboard.v ─────
 *
 * of_keyboard_state_t reports USB HID usage IDs -- a level-triggered
 * 256-bit map plus pressed/released edge masks already computed by the
 * input HAL -- so this only translates and forwards; it keeps no edge
 * bookkeeping of its own beyond the modifiers.
 *
 * Doom wants ASCII for printable keys and its own KEY_* codes otherwise,
 * and it collapses left/right modifiers onto a single code (KEY_LALT is
 * literally #defined to KEY_RALT).  That matches the vanilla bindings the
 * keys exist to serve: Ctrl fire, Alt strafe, Shift run. */
static int hid_to_doomkey(unsigned usage)
{
    if (usage >= 0x04u && usage <= 0x1Du) return 'a' + (int)(usage - 0x04u);
    if (usage >= 0x1Eu && usage <= 0x26u) return '1' + (int)(usage - 0x1Eu);
    /* HID F1..F10 are contiguous and so are Doom's; F11/F12 are not. */
    if (usage >= 0x3Au && usage <= 0x43u) return KEY_F1 + (int)(usage - 0x3Au);

    switch (usage) {
    case 0x27u: return '0';
    case 0x28u: return KEY_ENTER;
    case 0x29u: return KEY_ESCAPE;
    case 0x2Au: return KEY_BACKSPACE;
    case 0x2Bu: return KEY_TAB;
    case 0x2Cu: return ' ';
    case 0x2Du: return KEY_MINUS;
    case 0x2Eu: return KEY_EQUALS;
    case 0x2Fu: return '[';
    case 0x30u: return ']';
    case 0x31u: return '\\';
    case 0x33u: return ';';
    case 0x34u: return '\'';
    case 0x35u: return '`';
    case 0x36u: return ',';
    case 0x37u: return '.';
    case 0x38u: return '/';
    case 0x39u: return KEY_CAPSLOCK;
    case 0x44u: return KEY_F11;
    case 0x45u: return KEY_F12;
    case 0x46u: return KEY_PRTSCR;
    case 0x47u: return KEY_SCRLCK;
    case 0x48u: return KEY_PAUSE;
    case 0x49u: return KEY_INS;
    case 0x4Au: return KEY_HOME;
    case 0x4Bu: return KEY_PGUP;
    case 0x4Cu: return KEY_DEL;
    case 0x4Du: return KEY_END;
    case 0x4Eu: return KEY_PGDN;
    case 0x4Fu: return KEY_RIGHTARROW;
    case 0x50u: return KEY_LEFTARROW;
    case 0x51u: return KEY_DOWNARROW;
    case 0x52u: return KEY_UPARROW;
    case 0x53u: return KEY_NUMLOCK;
    /* Keypad: map to the same codes as the main keys so the numpad works
     * for weapon select and menu navigation. */
    case 0x58u: return KEY_ENTER;
    case 0x59u: return '1';
    case 0x5Au: return '2';
    case 0x5Bu: return '3';
    case 0x5Cu: return '4';
    case 0x5Du: return '5';
    case 0x5Eu: return '6';
    case 0x5Fu: return '7';
    case 0x60u: return '8';
    case 0x61u: return '9';
    case 0x62u: return '0';
    default:    return 0;
    }
}

static void poll_real_keyboard(void)
{
    static int prev_ctrl, prev_shift, prev_alt;
    of_keyboard_state_t kb;

    of_input_keyboard_state(&kb);
    if (!kb.present) {
        /* Unplugged mid-hold: release whatever we were reporting held. */
        if (prev_ctrl)  post_key(KEY_RCTRL,  0);
        if (prev_shift) post_key(KEY_RSHIFT, 0);
        if (prev_alt)   post_key(KEY_RALT,   0);
        prev_ctrl = prev_shift = prev_alt = 0;
        return;
    }

    for (unsigned w = 0; w < OF_KEYBOARD_WORDS; w++) {
        uint32_t dn = kb.keys_pressed[w];
        uint32_t up = kb.keys_released[w];
        while (dn) {
            unsigned b = (unsigned)__builtin_ctz(dn);
            dn &= dn - 1u;
            int k = hid_to_doomkey(w * 32u + b);
            if (k) post_key(k, 1);
        }
        while (up) {
            unsigned b = (unsigned)__builtin_ctz(up);
            up &= up - 1u;
            int k = hid_to_doomkey(w * 32u + b);
            if (k) post_key(k, 0);
        }
    }

    /* Collapse L/R onto one code, then edge off the collapsed level -- so
     * holding LCtrl and adding RCtrl does not post a second keydown. */
    int ctrl  = (kb.modifiers & 0x11u) != 0;
    int shift = (kb.modifiers & 0x22u) != 0;
    int alt   = (kb.modifiers & 0x44u) != 0;
    if (ctrl  != prev_ctrl)  post_key(KEY_RCTRL,  ctrl);
    if (shift != prev_shift) post_key(KEY_RSHIFT, shift);
    if (alt   != prev_alt)   post_key(KEY_RALT,   alt);
    prev_ctrl = ctrl; prev_shift = shift; prev_alt = alt;
}

#ifdef OF_HERETIC

/* Heretic Pocket buttons, by Options > CONTROLS scheme:
 *   DEFAULT — A fire, B tap use / hold run, X use item, Y next weapon, L1
 *     strafe mod (+ D-pad L/R), R1 action mod (+ D-pad U/D fly, L/R inventory,
 *     + Y prev weapon), L2 use, R2 fire, START menu, SELECT map.
 *   DISCO — A fire, B tap use / hold mod (+ D-pad fly/inventory, + Y prev
 *     weapon), X use item, Y next weapon, L1/R1 strafe; L2/R2 unused.
 * A / R2 / L2 drive fire/use via the joystick event (see axes above). */

/* Hold B this long for the DISCO modifier; a quick tap stays Use. */
#define HER_MOD_HOLD_MS 150

/* Key each held D-pad / Y is emitting, so toggling a modifier mid-hold can
 * swap it (release old, press new). */
static int her_key_up, her_key_down, her_key_left, her_key_right, her_key_y;

/* DISCO B-modifier state. */
static int her_b_down;
static int her_b_chord;
static unsigned int her_b_press_ms;

static void her_emit(int *slot, int key)   /* key 0 = released */
{
    if (key == *slot)
        return;
    if (*slot)
        post_key(*slot, 0);
    if (key)
        post_key(key, 1);
    *slot = key;
}

void I_PollInput(void)
{
    of_input_poll();
    poll_real_keyboard();

    of_input_state_t s;
    of_input_state(0, &s);
    filter_inactive_analog_axes(&s);

    /* L2/R2 come from the button bits, which the OS sets at a real pull; the
     * analog trigger values are nonzero at the lightest touch. */
    uint32_t curr = s.buttons;
    uint32_t down = curr & ~prev_buttons;
    uint32_t up   = ~curr &  prev_buttons;

    update_tap_use_release();

    if (control_scheme == CONTROL_SCHEME_DISCO)
    {
        /* DISCO: B tap = use / hold = modifier; L1/R1 = direct strafe. */
        int b = (curr & OF_BTN_B) != 0;
        if (b && !her_b_down)
        {
            her_b_down = 1;
            her_b_chord = 0;
            her_b_press_ms = of_time_ms();
        }

        /* Modifier engages only after a short hold, never while a menu is up. */
        int mod = b && !menuactive
               && (unsigned int)(of_time_ms() - her_b_press_ms) >= HER_MOD_HOLD_MS;

        her_emit(&her_key_up,    (curr & OF_BTN_UP)    ? (mod ? key_flyup     : KEY_UPARROW)    : 0);
        her_emit(&her_key_down,  (curr & OF_BTN_DOWN)  ? (mod ? key_flydown   : KEY_DOWNARROW)  : 0);
        her_emit(&her_key_left,  (curr & OF_BTN_LEFT)  ? (mod ? key_invleft   : KEY_LEFTARROW)  : 0);
        her_emit(&her_key_right, (curr & OF_BTN_RIGHT) ? (mod ? key_invright  : KEY_RIGHTARROW) : 0);
        her_emit(&her_key_y,     (curr & OF_BTN_Y)     ? (mod ? key_prevweapon : key_nextweapon) : 0);

        if (mod && (curr & (OF_BTN_UP | OF_BTN_DOWN | OF_BTN_LEFT | OF_BTN_RIGHT | OF_BTN_Y)))
            her_b_chord = 1;

        if (down & OF_BTN_L1)     post_key(key_strafeleft, 1);
        if (up   & OF_BTN_L1)     post_key(key_strafeleft, 0);
        if (down & OF_BTN_R1)     post_key(key_straferight, 1);
        if (up   & OF_BTN_R1)     post_key(key_straferight, 0);

        /* B released as a quick tap that never engaged the modifier -> Use. */
        if (!b && her_b_down)
        {
            her_b_down = 0;
            if (!her_b_chord
             && (unsigned int)(of_time_ms() - her_b_press_ms) < B_TAP_USE_MS)
                start_tap_use();
        }
    }
    else
    {
        /* DEFAULT: B tap = use / hold = run; L1 strafe-mod, R1 action-mod,
         * parked while a menu is up so the D-pad keeps navigating.  The action
         * modifier wins where both apply. */
        update_b_button(curr);

        int smod = !menuactive && (curr & OF_BTN_L1) != 0;
        int amod = !menuactive && (curr & OF_BTN_R1) != 0;

        her_emit(&her_key_up,    (curr & OF_BTN_UP)    ? (amod ? key_flyup   : KEY_UPARROW)   : 0);
        her_emit(&her_key_down,  (curr & OF_BTN_DOWN)  ? (amod ? key_flydown : KEY_DOWNARROW) : 0);
        her_emit(&her_key_left,  (curr & OF_BTN_LEFT)
                 ? (amod ? key_invleft  : smod ? key_strafeleft  : KEY_LEFTARROW)  : 0);
        her_emit(&her_key_right, (curr & OF_BTN_RIGHT)
                 ? (amod ? key_invright : smod ? key_straferight : KEY_RIGHTARROW) : 0);
        her_emit(&her_key_y,     (curr & OF_BTN_Y)
                 ? (amod ? key_prevweapon : key_nextweapon) : 0);
    }

    /* X = use item and START/SELECT are identical in both schemes. */
    if (down & OF_BTN_X)      post_key(key_useartifact, 1);
    if (up   & OF_BTN_X)      post_key(key_useartifact, 0);
    if (down & OF_BTN_START)  post_key(KEY_ESCAPE, 1);
    if (up   & OF_BTN_START)  post_key(KEY_ESCAPE, 0);
    if (down & OF_BTN_SELECT) post_key(KEY_TAB, 1);
    if (up   & OF_BTN_SELECT) post_key(KEY_TAB, 0);

    post_joystick_axes(&s, curr);

    prev_buttons = curr;
}

#elif defined(OF_HEXEN)

/* Hexen Pocket buttons, by Options > CONTROLS scheme:
 *   DEFAULT — A fire, B tap use / hold run, X jump, Y use item, L1 strafe mod
 *     (+ D-pad L/R), R1 action mod (+ D-pad U/D fly, L/R inventory, + X next
 *     weapon, + Y prev weapon), L2 use, R2 fire, START menu, SELECT map.
 *   DISCO — A fire, B tap use / hold mod, X use item, Y next weapon (B+Y prev),
 *     L/R jump (B+L/R strafe), B+D-pad U/D fly, B+D-pad L/R inventory; L2/R2
 *     unused.
 * A / R2 / L2 drive fire/use via the joystick event (see axes above). */

/* Hold B this long for the DISCO modifier; a quick tap stays Use. */
#define HEX_MOD_HOLD_MS 100

/* Key each held D-pad / X / Y / L / R is emitting, so toggling a modifier
 * mid-hold can swap it (release old, press new). */
static int hex_key_up, hex_key_down, hex_key_left, hex_key_right;
static int hex_key_x, hex_key_y, hex_key_l, hex_key_r;

/* DISCO B-modifier state. */
static int hex_b_down;
static int hex_b_chord;
static unsigned int hex_b_press_ms;

static void hex_emit(int *slot, int key)   /* key 0 = released */
{
    if (key == *slot)
        return;
    if (*slot)
        post_key(*slot, 0);
    if (key)
        post_key(key, 1);
    *slot = key;
}

void I_PollInput(void)
{
    of_input_poll();
    poll_real_keyboard();

    of_input_state_t s;
    of_input_state(0, &s);
    filter_inactive_analog_axes(&s);

    uint32_t curr = s.buttons;
    uint32_t down = curr & ~prev_buttons;
    uint32_t up   = ~curr &  prev_buttons;

    update_tap_use_release();

    if (control_scheme == CONTROL_SCHEME_DISCO)
    {
        /* DISCO: B tap = use / hold = modifier; L/R = jump (B+L/R strafe);
         * X = use item; Y = next weapon (B+Y prev). */
        int b = (curr & OF_BTN_B) != 0;
        if (b && !hex_b_down)
        {
            hex_b_down = 1;
            hex_b_chord = 0;
            hex_b_press_ms = of_time_ms();
        }

        /* Modifier engages only after a short hold, never while a menu is up. */
        int mod = b && !menuactive
               && (unsigned int)(of_time_ms() - hex_b_press_ms) >= HEX_MOD_HOLD_MS;

        hex_emit(&hex_key_up,    (curr & OF_BTN_UP)    ? (mod ? key_flyup      : KEY_UPARROW)    : 0);
        hex_emit(&hex_key_down,  (curr & OF_BTN_DOWN)  ? (mod ? key_flydown    : KEY_DOWNARROW)  : 0);
        hex_emit(&hex_key_left,  (curr & OF_BTN_LEFT)  ? (mod ? key_strafeleft  : KEY_LEFTARROW)  : 0);
        hex_emit(&hex_key_right, (curr & OF_BTN_RIGHT) ? (mod ? key_straferight : KEY_RIGHTARROW) : 0);
        hex_emit(&hex_key_y,     (curr & OF_BTN_Y)     ? (mod ? key_prevweapon  : key_nextweapon) : 0);
        hex_emit(&hex_key_l,     (curr & OF_BTN_L1)    ? (mod ? key_invleft     : key_jump)       : 0);
        hex_emit(&hex_key_r,     (curr & OF_BTN_R1)    ? (mod ? key_invright    : key_jump)       : 0);

        if (mod && (curr & (OF_BTN_UP | OF_BTN_DOWN | OF_BTN_LEFT | OF_BTN_RIGHT
                          | OF_BTN_Y | OF_BTN_L1 | OF_BTN_R1)))
            hex_b_chord = 1;

        if (down & OF_BTN_X)      post_key(key_useartifact, 1);
        if (up   & OF_BTN_X)      post_key(key_useartifact, 0);

        /* B released as a quick tap that never engaged the modifier -> Use. */
        if (!b && hex_b_down)
        {
            hex_b_down = 0;
            if (!hex_b_chord
             && (unsigned int)(of_time_ms() - hex_b_press_ms) < B_TAP_USE_MS)
                start_tap_use();
        }
    }
    else
    {
        /* DEFAULT: B tap = use / hold = run; L1 strafe-mod, R1 action-mod,
         * parked while a menu is up so the D-pad keeps navigating.  The action
         * modifier wins where both apply. */
        update_b_button(curr);

        int smod = !menuactive && (curr & OF_BTN_L1) != 0;
        int amod = !menuactive && (curr & OF_BTN_R1) != 0;

        hex_emit(&hex_key_up,    (curr & OF_BTN_UP)    ? (amod ? key_flyup   : KEY_UPARROW)   : 0);
        hex_emit(&hex_key_down,  (curr & OF_BTN_DOWN)  ? (amod ? key_flydown : KEY_DOWNARROW) : 0);
        hex_emit(&hex_key_left,  (curr & OF_BTN_LEFT)
                 ? (amod ? key_invleft  : smod ? key_strafeleft  : KEY_LEFTARROW)  : 0);
        hex_emit(&hex_key_right, (curr & OF_BTN_RIGHT)
                 ? (amod ? key_invright : smod ? key_straferight : KEY_RIGHTARROW) : 0);
        hex_emit(&hex_key_x,     (curr & OF_BTN_X)
                 ? (amod ? key_nextweapon : key_jump) : 0);
        hex_emit(&hex_key_y,     (curr & OF_BTN_Y)
                 ? (amod ? key_prevweapon : key_useartifact) : 0);
    }

    if (down & OF_BTN_START)  post_key(KEY_ESCAPE, 1);
    if (up   & OF_BTN_START)  post_key(KEY_ESCAPE, 0);
    if (down & OF_BTN_SELECT) post_key(KEY_TAB, 1);
    if (up   & OF_BTN_SELECT) post_key(KEY_TAB, 0);

    post_joystick_axes(&s, curr);

    prev_buttons = curr;
}

#else

/* Poll the buttons and emit keydown/keyup edges. Called from the main
 * loop (invoked from i_video.c's I_StartTic). */
void I_PollInput(void)
{
    of_input_poll();
    poll_real_keyboard();

    of_input_state_t s;
    of_input_state(0, &s);
    filter_inactive_analog_axes(&s);

    uint32_t curr = s.buttons;
    uint32_t down  = curr & ~prev_buttons;
    uint32_t up    = ~curr &  prev_buttons;

    update_tap_use_release();
    update_b_button(curr);

    for (unsigned i = 0; i < sizeof(BTN_MAP)/sizeof(BTN_MAP[0]); i++) {
        if (down & BTN_MAP[i].mask) post_key(BTN_MAP[i].key, 1);
        if (up   & BTN_MAP[i].mask) post_key(BTN_MAP[i].key, 0);
    }

    post_joystick_axes(&s, curr);

    prev_buttons = curr;
}

#endif
