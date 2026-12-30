package com.ethannicholas.mkdd;

import java.util.Locale;

final class Items {
    static final int KINDS = 22;
    static final int[] ORDER = {5, 18, 12, 6, 0, 17, 1, 2, 19, 13, 3, 4, 15, 8, 7, 21, 11, 14, 10};

    private static String text(String english, String french) {
        return Locale.getDefault().getLanguage().equals("fr") ? french : english;
    }

    static String name(int kind) {
        switch (kind) {
            case 0: return text("Green shell", "Carapace verte");
            case 1: return text("Bowser's shell", "Carapace de Bowser");
            case 2: return text("Red shell", "Carapace rouge");
            case 3: return text("Banana", "Banane");
            case 4: return text("Giant banana", "Banane g\u00e9ante");
            case 5: return text("Mushroom", "Champignon");
            case 6: return text("Star", "\u00c9toile");
            case 7: return text("Chain Chomp", "Chomp");
            case 8: return "Bob-omb";
            case 10: return text("Lightning", "\u00c9clair");
            case 11: return text("Yoshi egg", "\u0152uf de Yoshi");
            case 12: return text("Golden mushroom", "Champignon dor\u00e9");
            case 13: return text("Spiny shell", "Carapace \u00e0 \u00e9pines");
            case 14: return text("Heart", "C\u0153ur");
            case 15: return text("Fake item box", "Fausse bo\u00eete");
            case 17: return text("Triple green shells", "Trois carapaces vertes");
            case 18: return text("Triple mushrooms", "Trois champignons");
            case 19: return text("Triple red shells", "Trois carapaces rouges");
            case 21: return text("Fireballs", "Boules de feu");
            default: return text("Random (normal)", "Au hasard (normal)");
        }
    }

    static String button() {
        return text("ITEM", "OBJET");
    }
}
