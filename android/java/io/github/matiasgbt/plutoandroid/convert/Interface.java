package io.github.matiasgbt.plutoandroid.convert;

import java.io.File;
import java.io.IOException;
import java.nio.charset.Charset;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.Arrays;
import java.util.Locale;
import java.util.Map;
import java.util.TreeMap;
import java.util.function.Function;
import java.util.regex.MatchResult;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Adapts the interface of the game to a screen wider than 16:9, and adds what the port has in its menus.
 * It is tools/assets/wide.py, where each rule is explained: both have to write the same files, and
 * tests/test_convert.py checks it. The patterns avoid what the engines of Java and Android do differently:
 * every brace is escaped, and no group is repeated over long text, which fills the stack.
 */
public final class Interface {
    private static final int NATIVE = 1920;
    private static final int CENTER = 0, RIGHT = 1, CAMERA = 2;
    // One character for each byte: what is not changed comes out as it was, whatever its encoding.
    private static final Charset BYTES = StandardCharsets.ISO_8859_1;

    // File, what precedes the number, numbers, where it goes, times.
    private static final Object[][] SCRIPTS = {
        {"AwardMenuScripts", "local descriptionStartX = ", "1325", CENTER, 1},
        {"AwardMenuScripts", "local startX = ", "405", CENTER, 1},
        {"CodexScripts", "local chapterX = ", "480", CENTER, 1},
        {"CodexScripts", "\\bX = ", "\\d{3,4}", CENTER, 6},
        {"CombatPresentation", "Id = wrathStreakFront, OffsetX = ", "900", CENTER, 3},
        {"ConditionalItemData", "\\bItemStartX = ", "980", CENTER, 1},
        {"GhostAdminScreen", "local categoryTitleX = ", "480", CENTER, 1},
        {"GhostAdminScreen", "\\bX = ", "500", CENTER, 2},
        {"MetaUpgrades", "\\bX = ", "\\d{3,4}", CENTER, 5},
        {"MetaUpgrades", "screen\\.IconX = ", "\\d+", CENTER, 2},
        {"QuestData", "\\bItemStartX = ", "710", CENTER, 1},
        {"QuestLogScreen", "\\bX = ", "\\d{3}", CENTER, 3},
        {"RoomPresentation", "\\bRunDepthDisplayAnchor, OffsetX = ", "960", CENTER, 1},
        {"RoomPresentation", "\\n\\t+X = ", "\\d{3,4}", CENTER, 9},
        {"SeedControlScreen", "\\n\\tItemStartX = ", "1400", CENTER, 1},
        {"SeedControlScreen", "Group = \"Combat_Menu\", X = ", "550", CENTER, 2},
        {"UIData", "\\bEntryX = ", "510", CENTER, 1},
        {"UIData", "\\n\\t\\tX = ", "960", CENTER, 1},
        {"UIData", "\\n\\t\\tX = ", "1740", RIGHT, 1},
        {"UIData", "\\bTraitUIStart = ", "50", CAMERA, 1},
        {"UIData", "\\n\\tStartX = ", "40", CAMERA, 1},
        {"UIData", "\\n\\tIconStartX = ", "27", CAMERA, 1},
        {"TraitTrayScripts", "Group = \"Combat_Menu_TraitTray_Backing\", X = ", "450|160", CAMERA, 3},
        {"UpgradeChoice", "\\bX = ", "182", CENTER, 1},
        {"WeaponUpgradeScripts", "\\bX = ", "335", CENTER, 1},
    };
    private static final Object[][] SHADES = {
        {"AwardMenuScripts", 1}, {"GhostAdminScreen", 1}, {"MarketScreen", 1}, {"MetaUpgrades", 2}, {"MusicPlayerScreen", 1},
        {"QuestLogScreen", 1}, {"SeedControlScreen", 1}, {"SellTraitScripts", 1}, {"StoreScripts", 1}, {"UpgradeChoice", 1},
    };
    private static final Object[][] STRETCHED = {
        {"GUIAnimations", "Screens\\\\RoomTransition\\\\RoomTransition\\d*", 5},
        {"GUIAnimations", "GUI\\\\Screens\\\\LevelUpBackgroundSplatter", 1},
        {"GUIAnimations", "GUI\\\\Screens\\\\DialogueBackgroundSplatter", 1},
        {"GUIAnimations", "GUI\\\\Screens\\\\BoonBackgroundSplatter", 1},
        {"GUIAnimations", "GUI\\\\Screens\\\\EndCreditsVignette", 1},
        {"GUIAnimations", "GUI\\\\Screens\\\\Letterbox_01", 1},
        {"GUIAnimations", "Screens\\\\BloodFrame\\\\BloodFrame", 1},
        {"GUIAnimations", "GUI\\\\combat_shroud", 1},
        {"GUIAnimations", "GUI\\\\CritShroud(?:_Dark)?", 2},
        {"GUIAnimations", "Fx\\\\Vignette\\\\Vignette(?:Black|Overlay|Tintable)", 3},
        {"ObstacleAnimations", "Screens\\\\MainMenuBG\\\\MainMenuBG\\d*", 1},
        {"ObstacleAnimations", "Screens\\\\RemBG\\\\RemBG_Overlay", 1},
        {"ObstacleAnimations", "Fx\\\\Vignette\\\\VignetteTintable", 1},
        {"LaunchAnimations", "Launch\\\\load_bg_blank", 2},
        {"Fx", "Fx\\\\FullscreenAlert\\\\FullscreenAlert(?:Displace|Color)", 3},
        {"Fx", "Fx\\\\Vignette\\\\Vignette(?:HadesBloodstone|LavaA|LavaB|Poison)", 6},
    };

    private final File content;
    private final int width;
    private final int[] moves;
    private final Map<String, String> files = new TreeMap<>();

    private Interface(File romfs, int width) {
        content = new File(romfs, "Content");
        this.width = width;
        int half = (width - NATIVE) / 2;
        moves = new int[] {half, 2 * half, Math.min(90, half / 2)};
    }

    /** Writes in the folder `output` the files that change, with the paths they have in `romfs`. `hud` is hud.lua. */
    public static int convert(File romfs, File output, int width, byte[] hud) throws IOException, ConvertException {
        Interface all = new Interface(romfs, width);
        all.scripts();
        all.screens();
        all.mainMenu();
        all.animations();
        all.displaySettings();
        all.dataButtons();
        all.attacks();
        all.cast();
        String rooms = "Scripts/RoomManager.lua";
        all.files.put(rooms, all.text(rooms) + new String(hud, BYTES).replace("\r\n", "\n").replace("\n", "\r\n"));
        return all.write(output);
    }

    private byte[] original(String path) throws IOException {
        return Files.readAllBytes(new File(content, path).toPath());
    }

    private String text(String path) throws IOException {
        String text = files.get(path);
        if (text == null) files.put(path, text = new String(original(path), BYTES));
        return text;
    }

    /** `times` is how many there have to be; -1, any number. */
    private void replace(String path, String pattern, int times, Function<MatchResult, String> change) throws IOException, ConvertException {
        String text = text(path);
        Matcher matcher = Pattern.compile(pattern).matcher(text);
        StringBuilder out = new StringBuilder(text.length() + 256);
        int from = 0, count = 0;
        for (; matcher.find(); count++) {
            out.append(text, from, matcher.start()).append(change.apply(matcher.toMatchResult()));
            from = matcher.end();
        }
        check(path, pattern, count, times);
        files.put(path, out.append(text, from, text.length()).toString());
    }

    private static void check(String path, String what, int count, int times) throws ConvertException {
        if (times >= 0 && count != times) throw new ConvertException(path + ": " + what + " found " + count + " times instead of " + times);
    }

    /** In each block that starts with `start` and ends before `end`, changes the first `old`; only one block has to have it. */
    private void replaceInBlock(String path, String start, String end, String old, String now) throws IOException, ConvertException {
        String text = text(path);
        Matcher matcher = Pattern.compile(start).matcher(text);
        int count = 0, found = 0;
        while (matcher.find()) {
            int limit = text.indexOf(end, matcher.end()), at = text.indexOf(old, matcher.end());
            if (at < 0 || limit >= 0 && at > limit) continue;
            found = at;
            count++;
        }
        check(path, start + " with " + old.trim(), count, 1);
        files.put(path, text.substring(0, found) + now + text.substring(found + old.length()));
    }

    /** A number as Python writes it: the fewest digits that give it back. */
    static String number(double value) {
        if (value == 0) return "0.0";
        for (int digits = 0; ; digits++) {
            String text = String.format(Locale.ROOT, "%." + digits + "e", value);
            if (digits < 16 && Double.parseDouble(text) != value) continue;
            String plain = new java.math.BigDecimal(text).toPlainString();
            return plain.contains(".") ? plain : plain + ".0";
        }
    }

    private void scripts() throws IOException, ConvertException {
        for (Object[] rule : SCRIPTS) {
            int move = moves[(Integer) rule[3]];
            replace("Scripts/" + rule[0] + ".lua", "(" + rule[1] + ")(" + rule[2] + ")(?![\\d.])", (Integer) rule[4],
                    m -> m.group(1) + (Integer.parseInt(m.group(2)) + move));
        }
        replace("Scripts/UIData.lua", "\\nScreenCenterX = 1920/2", 1, m -> "\nScreenCenterX = " + width / 2);
        replace("Scripts/UIData.lua", "\\nScreenWidth = 1920", 1, m -> "\nScreenWidth = " + width);
        replace("Scripts/CombatPresentation.lua", "\\(1920/2\\)", 3, m -> "" + width / 2);
        String fraction = number(4.0 * width / NATIVE);
        for (Object[] rule : SHADES)
            replace("Scripts/" + rule[0] + ".lua", "(\\bShopBackgroundDim\\.Id, Fraction = )4\\b", (Integer) rule[1], m -> m.group(1) + fraction);
    }

    private void screens() throws IOException, ConvertException {
        screens("Game/GUI");
    }

    private void screens(String folder) throws IOException, ConvertException {
        File[] all = new File(content, folder).listFiles();
        if (all == null) throw new ConvertException(folder + ": it cannot be read");
        for (File file : all) {
            String path = folder + "/" + file.getName();
            if (file.isDirectory()) screens(path);
            if (!file.isFile() || !path.endsWith(".sjson")) continue;
            boolean inGame = file.getName().equals("InGameUI.sjson");  // drawn while playing: it uses the edges
            replace(path, "(\\n[ \\t]*X = )(-?\\d+)(?![\\d.])", -1, m -> {
                int x = Integer.parseInt(m.group(2));
                return m.group(1) + (x + (!inGame || 400 < x && x < 1500 ? moves[CENTER] : x < 400 ? 0 : moves[RIGHT]));
            });
            if (!inGame) replace(path, "(\\n[ \\t]*Width = )1920(?=\\s+Height = 1080)", -1, m -> m.group(1) + width);
        }
    }

    private void mainMenu() throws IOException, ConvertException {
        double scale = (double) width / NATIVE;
        String path = "Game/Animations/ObstacleAnimations.sjson";
        replace(path, "(\\n[ \\t]*)(FilePath = \"Screens\\\\(?:MainMenuIn\\\\MainMenuIn|MainMenuLoop\\\\MainMenuLoop)\")", 2,
                m -> m.group(1) + m.group(2) + m.group(1) + "Scale = " + number(scale));
        Pattern offset = Pattern.compile("(\\bOffset[XY] = )(-?[\\d.]+)");
        for (String name : new String[] {"MainMenuZagHair", "MainMenuZagBloodstone"})
            replace(path, "\\n[ \\t]*Name = \"" + name + "\"[^\\{\\}]*", 1, m -> {
                Matcher inside = offset.matcher(m.group());
                StringBuilder out = new StringBuilder();
                int from = 0;
                for (; inside.find(); from = inside.end())
                    out.append(m.group(), from, inside.start()).append(inside.group(1)).append(number(Double.parseDouble(inside.group(2)) * scale));
                return out.append(m.group().substring(from)).toString();
            });
        replace("Game/GUI/MainMenuScreen.sjson", "(\\n[ \\t]*Logo =\\s+\\{\\s+X = \\d+\\s+Y = )540", 1,
                m -> m.group(1) + (540 + (int) Math.rint(240 * (scale - 1))));
    }

    private void animations() throws IOException, ConvertException {
        String scale = number((double) width / NATIVE);
        for (Object[] rule : STRETCHED)
            replace("Game/Animations/" + rule[0] + ".sjson", "(\\n[ \\t]*)((?i:FilePath = \"" + rule[1] + "\"))", (Integer) rule[2],
                    m -> m.group(1) + m.group(2) + m.group(1) + "ScaleX = " + scale);
    }

    private void displaySettings() throws IOException, ConvertException {
        String console = "Game/GUI/Platform/NX/";
        for (String[] rule : new String[][] {{"PauseScreen", "GiveUpButton"}, {"SettingsMenuScreen", "LanguageButton"}})
            replace(console + rule[0] + ".sjson", "(\\n[ \\t]*" + rule[1] + " =\\s+\\{[^\\}]*AttachTo = )\"KeyMappingButton\"", 1,
                    m -> m.group(1) + "\"DisplaySettingsButton\"");
        replace(console + "PauseScreen.sjson", "OffsetY = 70", 3, m -> "OffsetY = 62");
        replace(console + "PauseScreen.sjson", "OffsetY = 100", 1, m -> "OffsetY = 78");
        replace("Game/GUI/PauseScreen.sjson", "(DisplaySettingsButton =[^\\}]*OffsetY = )60", 1, m -> m.group(1) + "76");
        String screen = "Game/GUI/ResolutionScreen.sjson";
        replace(screen, "(\\n[ \\t]*ResolutionButton =[^\\}]*?\\sY = )\\d+(\\s+Spacing = )\\d+", 1, m -> m.group(1) + "262" + m.group(2) + "62");
        replace(screen, "(\\n[ \\t]*FullScreenButton =[^\\}]*?\\sOffsetX = )-?\\d+", 1, m -> m.group(1) + "9000");
    }

    private void dataButtons() throws IOException, ConvertException {
        String[] exit = {"", "", "    ExitButton =", "    {", "      InheritFrom = \"SettingsButton\"", "      AttachTo = \"CloudSaveButton\"",
                         "      SelectedOnAnimation = \"MainMenuSelector_Console\"", "      HelpTextId = \"MainMenuScreen_Quit\"",
                         "      FontSize = 48", "      OffsetY = 75", "      FadeDelayMin = 2.4", "      FadeDelayMax = 2.41", "    }"};
        replace("Game/GUI/Platform/NX/MainMenuScreen.sjson", "(\\n    CloudSaveButton =\\s+\\{[^\\}]*FontSize = )64(\\s+OffsetY = )160([^\\}]*\\})", 1,
                m -> m.group(1) + "48" + m.group(2) + "130" + m.group(3) + String.join("\r\n", exit));
        File[] languages = new File(content, "Game/Text").listFiles(File::isDirectory);
        if (languages == null) throw new ConvertException("Game/Text: it cannot be read");
        for (File folder : languages) {
            String language = folder.getName();
            boolean spanish = language.equals("es");
            String path = "Game/Text/" + language + "/HelpText." + language + ".sjson";
            for (String[] rule : new String[][] {{"CloudSave", spanish ? "Importar datos" : "Import data"}, {"Quit", spanish ? "Exportar datos" : "Export data"}})
                replace(path, "(\\n[ \\t]*Id = \"MainMenuScreen_" + rule[0] + "\"\\s+DisplayName = \")[^\"\\n]*\"", 1, m -> m.group(1) + rule[1] + "\"");
        }
    }

    private void weapon(String name, String old, String now) throws IOException, ConvertException {
        replaceInBlock("Game/Weapons/PlayerWeapons.sjson", "\\n      Name = \"" + name + "\"(?=\\s)", "\n    }", "\n      " + old, "\n      " + now);
    }

    private void attacks() throws IOException, ConvertException {
        for (String name : new String[] {"SwordWeapon", "SwordWeapon2", "SwordWeapon3", "SwordParry", "BowSplitShot", "FistWeaponSpecial"})
            weapon(name, "FullyAutomatic = false", "FullyAutomatic = true");
        for (String name : new String[] {"SwordWeapon", "SwordWeapon2", "SwordWeapon3"})
            weapon(name, "ForceReleaseOnSwap = true", "ForceReleaseOnSwap = false");
        weapon("BowSplitShot", "FullyAutomatic = true", "FullyAutomatic = true\n      ForceReleaseOnFire = false");
    }

    private void cast() throws IOException, ConvertException {
        weapon("RangedWeapon", "FireOnRelease = false", "FireOnRelease = true\n      MinChargeToFire = 0");
        StringBuilder more = new StringBuilder();
        for (String[] rule : new String[][] {{"FireOnRelease", "false"}, {"MinChargeToFire", "1"}})
            more.append("\n\t\t\t{\n\t\t\t\tWeaponNames = WeaponSets.HeroNonPhysicalWeapons,\n\t\t\t\tWeaponProperty = \"").append(rule[0])
                .append("\",\n\t\t\t\tChangeValue = ").append(rule[1]).append(",\n\t\t\t\tChangeType = \"Absolute\",\n\t\t\t},");
        for (String name : new String[] {"RapidCastTrait", "BowLoadAmmoTrait"}) {
            String path = "Scripts/TraitData.lua", text = text(path);
            Matcher start = Pattern.compile("\\n\\t" + name + " =\\s*\\{").matcher(text);
            Matcher list = Pattern.compile("\\n\\t\\tPropertyChanges =\\s*\\{").matcher(text);
            int count = 0, at = 0;
            while (start.find()) {
                int limit = text.indexOf("\n\t}", start.end());
                if (!list.find(start.end()) || limit >= 0 && list.start() > limit) continue;
                at = list.end();
                count++;
            }
            check(path, name, count, 1);
            files.put(path, text.substring(0, at) + more + text.substring(at));
        }
    }

    private int write(File output) throws IOException {
        int written = 0;
        for (Map.Entry<String, String> file : files.entrySet()) {
            byte[] data = file.getValue().getBytes(BYTES);
            if (Arrays.equals(data, original(file.getKey()))) continue;
            File target = new File(output, "Content/" + file.getKey());
            Files.createDirectories(target.getParentFile().toPath());
            Files.write(target.toPath(), data);
            written++;
        }
        return written;
    }

    /** For the tests, on the PC: RomFS folder, output, width and hud.lua. */
    public static void main(String[] args) throws IOException, ConvertException {
        System.out.println(convert(new File(args[0]), new File(args[1]), Integer.parseInt(args[2]), Files.readAllBytes(Paths.get(args[3]))));
    }
}
