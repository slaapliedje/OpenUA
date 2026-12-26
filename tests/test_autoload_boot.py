"""The `autoload.dat` boot option resumes a save with no keystrokes.

The option skips BOTH menus, which is exactly what makes it worth a test: the
faithful boot path it bypasses is also the one that loads the UI palette, and
the first cut of this feature rendered the dungeon perfectly with every scrap
of HUD text invisible (`port_hud_text_clut` bails on `g_menu_state != 1`, so
the dungeon's clut 129 leaves the text indices grey-on-grey). Nothing crashed
and nothing logged — it just looked like a font bug. A log assertion cannot
see that, so the happy-path case also LOOKS at the frame: it counts the cyan
pixels of the roster's selected-name text, which the grey-on-grey failure
wipes out (CYAN_OK below is a healthy frame; the shield cursor alone is a
few hundred).

Three cases, one boot each:

  armed + real slot   -> `autoload: resumed`, no `menu: modal up`
  armed + dead slot   -> `autoload: no such slot`, and the FAITHFUL menu boot
  not armed           -> the faithful menu boot, no autoload line at all

The middle case is the one that guards the interesting invariant: ua_main only
skips the menu when the slot actually opens, so a dud configuration must not
strand the player in a menu-less Training Hall.

Each boot is a Hatari of its own on a private tree (tests/hatari_boot.py):
HEIRS current, save B staged; nothing is written into data/work/gamedata,
and no other Hatari on the machine is touched.

Marked slow: three emulator boots. Run with `make test-slow`.
"""
import os

import pytest

import hatari_boot as hb

DESIGN = "HEIRS.DSN"
SAVE = os.path.join(hb.GAMEDATA, DESIGN, "SavGamB.csv")
PRG = os.path.join(hb.REPO, "frua.prg")
CYAN_OK = 976     # a healthy frame (Hatari screenshot, 690x566)
CYAN_MIN = 400

pytestmark = pytest.mark.slow


def _requirements():
    if hb.HATARI is None:
        return "hatari not installed"
    if not os.path.isfile(PRG):
        return "frua.prg not built"
    if not os.path.exists(SAVE):
        return "game data not staged (data/work/gamedata, HEIRS.DSN save B)"
    if not os.path.exists(hb.tos_of(hb.falcon_args())):
        return "no Falcon TOS image"
    return None


def _boot(tmp_path, autoload, markers, **kw):
    tree = tmp_path / "gd"
    tree.mkdir()
    hb.make_tree(str(tree), PRG, design=DESIGN, autoload=autoload,
                 save_from=SAVE if autoload == "B" else None)
    return hb.boot(str(tree), hb.falcon_args(), markers, str(tmp_path), **kw)


def _cyan_pixels(png):
    """Pixels of the roster's cyan selected-name colour (index 11).

    This is the one thing the missing-UI-palette failure destroys while leaving
    everything else looking right: the dungeon clut overwrites the low text
    indices, so names/coords/labels come out grey-on-grey.
    """
    from PIL import Image

    im = Image.open(png).convert("RGB")
    px = im.tobytes()
    return sum(1 for i in range(0, len(px), 3)
               if px[i + 2] > 140 and px[i + 1] > 120 and px[i] < 110)


@pytest.fixture
def need():
    reason = _requirements()
    if reason:
        pytest.skip(reason)


def test_armed_autoload_resumes_without_keystrokes(need, tmp_path):
    log, png = _boot(tmp_path, "B", ["autoload: resumed"], settle_s=30,
                     shoot=True)

    assert "autoload: resumed" in log, (
        "autoload.dat armed with slot B but the engine did not resume.\n"
        + hb.tail(log))
    assert "menu: modal up" not in log, (
        "the menus were supposed to be skipped, but a modal came up")

    pytest.importorskip("PIL", reason="Pillow needed for the frame check")
    assert png, "no screenshot captured"
    hb.keep(png, "autoload.png")
    cyan = _cyan_pixels(png)
    assert cyan > CYAN_MIN, (
        "the play screen came up with no readable HUD text (%d cyan pixels, "
        "healthy is ~%d). That is the missing-UI-palette failure: skipping "
        "the main menu skipped load_menu_ui, so port_hud_text_clut bails and "
        "the roster/coords/labels render grey-on-grey." % (cyan, CYAN_OK))


def test_dead_slot_falls_back_to_the_faithful_menu(need, tmp_path):
    log, _ = _boot(tmp_path, "J", ["menu: modal up"])

    assert "autoload: no such slot" in log, "the dead slot was not reported"
    assert "menu: modal up" in log, (
        "a dead slot must leave the faithful menu boot alone — otherwise the "
        "player lands in a Training Hall with no menu behind it")


def test_unarmed_boot_is_unchanged(need, tmp_path):
    log, _ = _boot(tmp_path, None, ["menu: modal up"])

    assert "menu: modal up" in log, "the default boot no longer reaches the menu"
    assert "autoload:" not in log, "the option logged despite not being armed"
