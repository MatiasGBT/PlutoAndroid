"""Adapts the interface of the game to a screen wider than 16:9.

Usage: python wide.py ROMFS OUTPUT [--width 2400]

The game places its interface in a space of 1920x1080. The recompiler can widen that space
(recomp.py --width); this moves the interface to match: what is in the middle stays in the middle,
what is next to an edge stays next to it, and what covers the screen still covers it. The column of
abilities on the left also leaves room for the camera of the phone.

It writes to OUTPUT only the files that change, with the paths they have in ROMFS, which is not
modified. Every rule says how many times it applies: with another version of the game it stops.
"""
import argparse
import re
import sys
from pathlib import Path

NATIVE = 1920
CENTER, RIGHT, CAMERA = "center", "right", "camera"  # how something moves

# (file, what precedes the number, numbers, where it goes, times)
SCRIPTS = [
    ("AwardMenuScripts", r"local descriptionStartX = ", "1325", CENTER, 1),
    ("AwardMenuScripts", r"local startX = ", "405", CENTER, 1),
    ("CodexScripts", r"local chapterX = ", "480", CENTER, 1),
    ("CodexScripts", r"\bX = ", r"\d{3,4}", CENTER, 6),
    ("CombatPresentation", r"Id = wrathStreakFront, OffsetX = ", "900", CENTER, 3),
    ("ConditionalItemData", r"\bItemStartX = ", "980", CENTER, 1),
    ("GhostAdminScreen", r"local categoryTitleX = ", "480", CENTER, 1),
    ("GhostAdminScreen", r"\bX = ", "500", CENTER, 2),
    ("MetaUpgrades", r"\bX = ", r"\d{3,4}", CENTER, 5),
    ("MetaUpgrades", r"screen\.IconX = ", r"\d+", CENTER, 2),
    ("QuestData", r"\bItemStartX = ", "710", CENTER, 1),
    ("QuestLogScreen", r"\bX = ", r"\d{3}", CENTER, 3),
    ("RoomPresentation", r"\bRunDepthDisplayAnchor, OffsetX = ", "960", CENTER, 1),
    ("RoomPresentation", r"\n\t+X = ", r"\d{3,4}", CENTER, 9),
    ("SeedControlScreen", r"\n\tItemStartX = ", "1400", CENTER, 1),
    ("SeedControlScreen", r"Group = \"Combat_Menu\", X = ", "550", CENTER, 2),
    ("UIData", r"\bEntryX = ", "510", CENTER, 1),
    ("UIData", r"\n\t\tX = ", "960", CENTER, 1),
    ("UIData", r"\n\t\tX = ", "1740", RIGHT, 1),
    ("UIData", r"\bTraitUIStart = ", "50", CAMERA, 1),
    ("UIData", r"\n\tStartX = ", "40", CAMERA, 1),
    ("UIData", r"\n\tIconStartX = ", "27", CAMERA, 1),
    ("TraitTrayScripts", r"Group = \"Combat_Menu_TraitTray_Backing\", X = ", "450|160", CAMERA, 3),
    ("UpgradeChoice", r"\bX = ", "182", CENTER, 1),
    ("WeaponUpgradeScripts", r"\bX = ", "335", CENTER, 1),
]
# The same, for text that does not hold a position. {width}, {center} and {scale} are replaced.
SCRIPT_TEXT = [
    ("UIData", r"\nScreenCenterX = 1920/2", "\nScreenCenterX = {center}", 1),
    ("UIData", r"\nScreenWidth = 1920", "\nScreenWidth = {width}", 1),
    ("CombatPresentation", r"\(1920/2\)", "{center}", 3),
]
# The shade behind a menu is a rectangle, enlarged just enough to cover the screen.
SHADES = {"AwardMenuScripts": 1, "GhostAdminScreen": 1, "MarketScreen": 1, "MetaUpgrades": 2, "MusicPlayerScreen": 1,
          "QuestLogScreen": 1, "SeedControlScreen": 1, "SellTraitScripts": 1, "StoreScripts": 1, "UpgradeChoice": 1}
# Images of 1920x1080 drawn over the whole screen: they are stretched. Animations that inherit from them
# follow. The ones with people in them, and the frames of the menus, stay as they are.
STRETCHED = {
    "GUIAnimations": [(r"Screens\\RoomTransition\\RoomTransition\d*", 5), (r"GUI\\Screens\\LevelUpBackgroundSplatter", 1),
                      (r"GUI\\Screens\\DialogueBackgroundSplatter", 1), (r"GUI\\Screens\\BoonBackgroundSplatter", 1),
                      (r"GUI\\Screens\\EndCreditsVignette", 1), (r"GUI\\Screens\\Letterbox_01", 1),
                      (r"Screens\\BloodFrame\\BloodFrame", 1), (r"GUI\\combat_shroud", 1), (r"GUI\\CritShroud(?:_Dark)?", 2),
                      (r"Fx\\Vignette\\Vignette(?:Black|Overlay|Tintable)", 3)],
    "ObstacleAnimations": [(r"Screens\\MainMenuBG\\MainMenuBG\d*", 1), (r"Screens\\RemBG\\RemBG_Overlay", 1),
                           (r"Fx\\Vignette\\VignetteTintable", 1)],
    "LaunchAnimations": [(r"Launch\\load_bg_blank", 2)],
    "Fx": [(r"Fx\\FullscreenAlert\\FullscreenAlert(?:Displace|Color)", 3),
           (r"Fx\\Vignette\\Vignette(?:HadesBloodstone|LavaA|LavaB|Poison)", 6)],
}


class Wide:
    def __init__(self, romfs, output, width):
        self.romfs, self.output, self.width = romfs, output, width
        self.half = (width - NATIVE) // 2
        # An edge gets at most what the camera of the phone needs: 90 on a screen 2400 wide.
        self.moves = {CENTER: self.half, RIGHT: 2 * self.half, CAMERA: min(90, self.half // 2), None: 0}
        self.files = {}

    def text(self, path):
        if path not in self.files:
            # Bytes that are not UTF-8 and line endings come out as they were.
            self.files[path] = (self.romfs / "Content" / path).read_bytes().decode("utf-8", "surrogateescape")
        return self.files[path]

    def replace(self, path, pattern, new, times):
        text, count = re.subn(pattern, new, self.text(path))
        if times is not None and count != times:
            sys.exit(f"{path}: {pattern!r} found {count} times instead of {times}")
        self.files[path] = text
        return count

    def scripts(self):
        for name, before, number, side, times in SCRIPTS:
            self.replace(f"Scripts/{name}.lua", rf"({before})({number})(?![\d.])",
                         lambda m, side=side: f"{m[1]}{int(m[2]) + self.moves[side]}", times)
        values = {"width": self.width, "center": self.width // 2}
        for name, old, new, times in SCRIPT_TEXT:
            self.replace(f"Scripts/{name}.lua", old, new.format(**values), times)

        for name, times in SHADES.items():
            self.replace(f"Scripts/{name}.lua", r"(\bShopBackgroundDim\.Id, Fraction = )4\b",
                         lambda m: f"{m[1]}{4 * self.width / NATIVE}", times)

    def screens(self):
        """The menus of the engine. Their components have an X, or are attached to another one."""
        root = self.romfs / "Content"
        for file in sorted((root / "Game/GUI").rglob("*.sjson")):
            path = file.relative_to(root).as_posix()
            in_game = file.name == "InGameUI.sjson"  # drawn while playing: it uses the edges

            def move(m):
                x = int(m[2])
                side = CENTER if not in_game or 400 < x < 1500 else None if x < 400 else RIGHT
                return f"{m[1]}{x + self.moves[side]}"
            self.replace(path, r"(\n[ \t]*X = )(-?\d+)(?![\d.])", move, None)
            if not in_game:
                self.replace(path, r"(\n[ \t]*Width = )1920(?=\s+Height = 1080)", rf"\g<1>{self.width}", None)

    def main_menu(self):
        """Its picture has the background in it: it is enlarged, and lowered so that the head fits."""
        scale = self.width / NATIVE
        self.replace("Game/Animations/ObstacleAnimations.sjson",
                     r'(\n[ \t]*)(FilePath = "Screens\\(?:MainMenuIn\\MainMenuIn|MainMenuLoop\\MainMenuLoop)")',
                     lambda m: f"{m[1]}{m[2]}{m[1]}Scale = {scale}", 2)
        # The hair of Zagreus and his stone are drawn over it. They grow with it, but their place does not.
        for name in ("MainMenuZagHair", "MainMenuZagBloodstone"):
            self.replace("Game/Animations/ObstacleAnimations.sjson", rf'(\n[ \t]*Name = "{name}"[^{{}}]*)',
                         lambda m: re.sub(r"(\bOffset[XY] = )(-?[\d.]+)", lambda n: f"{n[1]}{float(n[2]) * scale}", m[1]), 1)
        self.replace("Game/GUI/MainMenuScreen.sjson", r"(\n[ \t]*Logo =\s+\{\s+X = \d+\s+Y = )540",
                     lambda m: f"{m[1]}{540 + round(240 * (scale - 1))}", 1)

    def animations(self):
        for name, images in STRETCHED.items():
            for image, times in images:
                self.replace(f"Game/Animations/{name}.sjson", rf'(\n[ \t]*)((?i:FilePath = "{image}"))',
                             lambda m: f"{m[1]}{m[2]}{m[1]}ScaleX = {self.width / NATIVE}", times)

    def display_settings(self):
        """The screen of the resolutions, hidden on the console. The runtime writes its rows."""
        nx = "Game/GUI/Platform/NX/"
        for name, below in ("PauseScreen", "GiveUpButton"), ("SettingsMenuScreen", "LanguageButton"):
            self.replace(f"{nx}{name}.sjson", rf'(\n[ \t]*{below} =\s+\{{[^}}]*AttachTo = )"KeyMappingButton"',
                         r'\1"DisplaySettingsButton"', 1)
        self.replace(f"{nx}PauseScreen.sjson", r"OffsetY = 70", "OffsetY = 62", 3)
        self.replace(f"{nx}PauseScreen.sjson", r"OffsetY = 100", "OffsetY = 78", 1)
        # This one is closer to the one above than its distance says.
        self.replace("Game/GUI/PauseScreen.sjson", r"(DisplaySettingsButton =[^}]*OffsetY = )60", r"\g<1>76", 1)
        screen = "Game/GUI/ResolutionScreen.sjson"
        self.replace(screen, r"(\n[ \t]*ResolutionButton =[^}]*?\sY = )\d+(\s+Spacing = )\d+", r"\g<1>262\g<2>62", 1)
        # What a computer has and a phone does not, out of the screen. The runtime also hides it.
        self.replace(screen, r"(\n[ \t]*FullScreenButton =[^}]*?\sOffsetX = )-?\d+", r"\g<1>9000", 1)

    def data_buttons(self):
        """Two buttons in the main menu, to import and export the saves, in place of the cross-saves. The
        second one is the one to quit, which main hides on the console (tools/recomp/wide.py)."""
        self.replace("Game/GUI/Platform/NX/MainMenuScreen.sjson",
                     r"(\n    CloudSaveButton =\s+\{[^}]*FontSize = )64(\s+OffsetY = )160([^}]*\})",
                     lambda m: f"{m[1]}48{m[2]}130{m[3]}" + """

    ExitButton =
    {
      InheritFrom = "SettingsButton"
      AttachTo = "CloudSaveButton"
      SelectedOnAnimation = "MainMenuSelector_Console"
      HelpTextId = "MainMenuScreen_Quit"
      FontSize = 48
      OffsetY = 75
      FadeDelayMin = 2.4
      FadeDelayMax = 2.41
    }""".replace("\n", "\r\n"), 1)
        for folder in sorted((self.romfs / "Content/Game/Text").iterdir()):
            if not folder.is_dir():
                continue
            texts = ("Importar datos", "Exportar datos") if folder.name == "es" else ("Import data", "Export data")
            for name, text in zip(("CloudSave", "Quit"), texts):
                self.replace(f"Game/Text/{folder.name}/HelpText.{folder.name}.sjson",
                             rf'(\n[ \t]*Id = "MainMenuScreen_{name}"\s+DisplayName = ")[^"\n]*"', rf'\g<1>{text}"', 1)

    def attacks(self):
        """Holding the button of an attack repeats it, as some weapons and the Excalibur already do.
        Those that charge or throw while it is held are left alone."""
        for weapon in ("SwordWeapon", "SwordWeapon2", "SwordWeapon3", "SwordParry", "BowSplitShot", "FistWeaponSpecial"):
            self.replace("Game/Weapons/PlayerWeapons.sjson",
                         rf'(\n      Name = "{weapon}"\s(?:(?!\n    \}})[\s\S])*?\n      FullyAutomatic = )false', r"\1true", 1)
        # Each hit of the sword gives way to the next one, and that counted as lifting the button.
        for weapon in ("SwordWeapon", "SwordWeapon2", "SwordWeapon3"):
            self.replace("Game/Weapons/PlayerWeapons.sjson",
                         rf'(\n      Name = "{weapon}"\s(?:(?!\n    \}})[\s\S])*?\n      ForceReleaseOnSwap = )true', r"\1false", 1)
        # The special of the bow takes from the bow that each shot lifts the button.
        self.replace("Game/Weapons/PlayerWeapons.sjson",
                     r'(\n      Name = "BowSplitShot"\s(?:(?!\n    \})[\s\S])*?\n      FullyAutomatic = true)',
                     r"\1\n      ForceReleaseOnFire = false", 1)

    def cast(self):
        """The cast shows where it goes while its button is held, and fires on release, as the one of
        Dionysus already does. Without a minimum, a short press fires too instead of being lost."""
        self.replace("Game/Weapons/PlayerWeapons.sjson",
                     r'(\n      Name = "RangedWeapon"\s(?:(?!\n    \})[\s\S])*?\n      FireOnRelease = )false',
                     r"\1true\n      MinChargeToFire = 0", 1)
        # With these it has to answer while it is held. The game says so itself in the one of Dionysus.
        # The minimum goes back too: without it, a short press of the burst fired twice at times.
        for trait in ("RapidCastTrait", "BowLoadAmmoTrait"):
            self.replace("Scripts/TraitData.lua",
                         rf"(\n\t{trait} =\s*\{{(?:(?!\n\t\}})[\s\S])*?\n\t\tPropertyChanges =\s*\{{)",
                         r"""\1
\t\t\t{
\t\t\t\tWeaponNames = WeaponSets.HeroNonPhysicalWeapons,
\t\t\t\tWeaponProperty = "FireOnRelease",
\t\t\t\tChangeValue = false,
\t\t\t\tChangeType = "Absolute",
\t\t\t},
\t\t\t{
\t\t\t\tWeaponNames = WeaponSets.HeroNonPhysicalWeapons,
\t\t\t\tWeaponProperty = "MinChargeToFire",
\t\t\t\tChangeValue = 1,
\t\t\t\tChangeType = "Absolute",
\t\t\t},""", 1)

    def hud(self):
        """Lets the player enlarge what is shown while playing. After the other scripts are loaded."""
        path = "Scripts/RoomManager.lua"
        self.files[path] = self.text(path) + (Path(__file__).parent / "hud.lua").read_text("utf-8").replace("\n", "\r\n")

    def write(self):
        written = 0
        for path, text in self.files.items():
            data = text.encode("utf-8", "surrogateescape")
            if data == (self.romfs / "Content" / path).read_bytes():
                continue
            target = self.output / "Content" / path
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)
            written += 1
        return written


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("romfs", type=Path)
    ap.add_argument("output", type=Path, help="a folder wideNNNN is made in it, NNNN being the width")
    ap.add_argument("--width", type=int, default=2400, help="of the space of the interface, for a height of 1080")
    args = ap.parse_args()
    if args.width < NATIVE or args.width % 2:
        ap.error("the width must be even and at least 1920")
    wide = Wide(args.romfs, args.output / f"wide{args.width}", args.width)
    wide.scripts(), wide.screens(), wide.main_menu(), wide.animations()
    wide.display_settings(), wide.data_buttons(), wide.attacks(), wide.cast(), wide.hud()
    print(f"{wide.write()} files in {wide.output}")


if __name__ == "__main__":
    main()
