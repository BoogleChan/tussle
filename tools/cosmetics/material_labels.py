#!/usr/bin/env python3
"""Cosmetics: what each texture of a fighter's first costume is (docs/cosmetics-2026-12-22.md, "Materials").

The labels were made by looking at every texture of every fighter's neutral costume beside its other costumes
(2026-12-23). A number is the surface's place in cosmetics::scan_costume's list for that costume. "~" before a name: the
texture shows several things (an eye and the skin around it), so its places go to the material each is like.

  python tools/cosmetics/material_labels.py > src/port/runtime/cosmetics/material_labels.inc

SPDX-License-Identifier: GPL-2.0-or-later
"""
LABELS = {
    0: "1,3,5:Boots 6,8,10,12,14,21,25:Suit 16:~Suit 18,23,52:Pads 20,32:Gold 28:~Helmet 34:Helmet 38:Visor 30,36:Skin 37:Mouth "
       "0,39,40,42,48,49,50:Belt 47:Buckle 51,53:Metal 43,44,45:Gloves",
    1: "0,2,4,7,9,11,22:Fur 6,20:~Fur 12,13:~Eyes 25:Eyes 14,15,16,17,19,26:Skin 24:~Skin 18:~Mouth 27,28:~Far model 29:Tie 30:Teeth",
    2: "0:~Flight suit 1,2:Flight suit 3:Belt 4:Buckle 28:Trim 5,6,8,9:Boots 7:Scarf 10:~Eyes 11,15,25,31:Fur 12,14,18:~Fur 13:~Nose 16,17:Mouth 19:Cuffs "
       "20,21,22,24:Jacket 23:~Jacket 26,27:Gloves 29,30:Headset",
    4: "0:~Face 1:Mouth 2:Body 3:Feet",
    5: "0,53:Bands 52,54,55,56,57:Spikes 1,21,29:Shell 10,34:~Shell 3,28:Belly 8:~Belly 4,5,7,11,12,13,14,15,16,38,40:Skin 6,27:Horns 17,45:~Eyes "
       "18,25,31,46:Hair 20,33:Muzzle 23,24:Mouth 39:~Far model 51:Spikes",
    6: "0,5,6,7,20:Tunic 1,3:~Tunic 12:Cap 2,4:Belt 8,9,10,11,15:Hair 13,19:Mouth 14,30:Skin 16:~Skin 17,18:~Eyes 21,43,44:Shirt "
       "33,34:Tights 22,23,27,41,42:Leather 24,25,26:Boots 28,29,31:Gauntlets 32:Earring 35,36,37,38,39,40:~Far model 45,46,47:Sword 48,49:Shield 51,52:Sheath",
    7: "0,1,2,4:Overalls 3:Buttons 5,7:Shirt 8,19,20,21,24,25:Hat 11:~Hat 6,13,14,16:Skin 9:~Eyes 12,22:Hair 26:Mustache 23:~Mouth "
       "27,29:Shoes 30,31,32:Gloves 33,34,35:~Far model",
    8: "0,1,2,4:Overalls 3:Buttons 5,7:Shirt 8,15,16,17,20,21:Hat 10:~Hat 6,12,13,14:Skin 9:~Eyes 11,18:Hair 22:Mustache 19:~Mouth "
       "23,25:Shoes 26,27,28:Gloves 29,30,31:~Far model",
    9: "1,2,3:~Tunic 5,7,8,9,16:Tunic 4,14:Belt 0,15,17,31:Trim 18:Armor 32,33,36:Pants 47,48:Cape 49:Cape lining 34,35:Boots 38:~Boots "
       "37:Cuffs 6:~Gloves 10,11,51,52,53,54,55:Gold 12:Leather 13,20,22,24:Skin 19:Gem 21,25:~Eyes 23:Mouth 26,28,29:Hair 50:Sheath "
       "56,57:~Tiara 58:Sword 39,40,41,42,43,44,45,46:~Far model",
    10: "0:~Tail 10:Tail 1,12:~Eyes 2,3,5,6,7,8,9,11,13,14,15:Skin 4:Mouth 16,17:~Far model",
    11: "0,21:Shirt 1,2,3:Cap 4,11:Skin 6,8:~Eyes 5:Hair 7:~Hair 9:Mouth 10,24:Shorts 26:~Shorts 13,14,16:Socks 15:Shoes "
        "17,19,25,27,30,32:Backpack 22,23:~Far model",
    12: "0,3:~Dress 1,2,20,21,22,33,34,36:Dress 5,6,37,39:Gems 7,12:~Eyes 8,9,10,18:Skin 23:~Skin 11:Mouth 13,14,15,16,17:Hair "
        "19,35:Gloves 24:Shoes 38:Gold 4:Crown 25,26,28,29,31:~Far model",
    13: "0,7:Fur 1,2,5,6:~Fur 3:Mouth 4,9:~Eyes 8:Nose",
    14: "0:~Face 1:Mouth 2:Hair 3,4,8,17,18,21:Parka 20:~Parka 5,19:Fur trim 6:Mittens 9,11:Pants 10:Boots 12:~Boots 7:Cleats 22,23,24:Hammer",
    15: "0:Body 1:~Body 2:~Eyes 3,6:Mouth",
    16: "0,3,4,8,13:Chest armor 9,14,31,32,34:Waist armor 5,6,10,12,15,17,20,22,23,24,33,35,36,37,39,40:Suit 1,2,7,11,18,21:Joints "
        "16:Soles 41,42,43:Visor 44,45,46,48:Cannon 19,25,26,27,28,29,30,38,47:~Far model",
    17: "0:Skin 8,9,11,14:~Skin 1,10,13:Belly 2:Shoes 3,4:Soles 5,6:Saddle 7,12:Spines 18:~Eyes",
    18: "0,1,2,3,4,6,7,14,15,16,39,40,44:Gold 5,37,38:~Gold 8,13:Gloves 9,10,41:~Dress 11,12,42:Dress 17,18,19:Hair 20,23:Skin "
        "21,27:~Skin 22:~Mouth 24,26:~Eyes 28:Mouth 30:Shoes 36:Tabard 29:Tights 43:Gem 31,32,33,35:~Far model",
    19: "0,1,5,8,11,22:Suit 3,6,7:~Suit 2,9,10,12,13:Cloth 4,17,18:Wraps 21:~Wraps 14:~Tabard 15,16:~Eyes 19:Hair 20:Skin "
        "23,24,25,26,27:~Far model",
    20: "1,2,8:Pants 0,3,5,7:Boots 19,20,21:Jacket 10,22:~Jacket 23:Jacket lining 9:Scarf 4:Belt 6:Buckle 11,12,25:Feathers 18:~Feathers 13,24:~Eyes "
        "14,15:~Beak 16,17:Beak",
    21: "0,1,2,15,30,32:Tunic 14:Cap 3,6,16,17,18:Skin 23,24:~Skin 4,5:~Eyes 7:~Hair 10,11,12,13:Hair 8,9:Mouth 19,34,35:Leather "
        "20,21,22:Boots 31,33:Belt 36,39:Sword 37,38,40,41:Shield 42,43:Sheath 25,26,27,28,29:~Far model",
    22: "0,1,3,4:Coat 2:~Shirt 5:Buttons 6,7,8,9,10,35,39:Metal 12:~Eyes 13,14,16,17:Skin 15,19,20:Hair 21:Mustache 18:~Mouth "
        "22,24:Shoes 25,26,27:Gloves 28,29,30,31:Pants 37,38:Band 32,33,34:~Far model",
    23: "0,13,15,47:~Armor 5,7,11,12,48:Tunic 2,14,16,40,51,57:Metal 3,4:Belt 6,8,46,50:Cape lining 45:Cape 9,21,25,26,34:Skin "
        "10:Trim 17,18:Hair 22,28:~Hair 19:Headband 23,24:~Eyes 27:Mouth 30,31,36,37:Boots 32:~Sleeves 33:~Gloves 35,38,39:Pants "
        "54,55,56:Gold 58:Armor 59:Sword 41,42,43,44:~Far model",
    24: "0,1,8:Fur 2,4,9:~Eyes 3,6,7:~Fur 5:~Mouth",
    25: "0,2,12,13,14,15,16,19,38,39,41,54:Armor 24,35,49,50:Gem 1,9,17:Trim 18:~Trim 3,4,5,6,7,8,11,32,37:~Plates 10,28,47:Sash 20,21:Hair 22,36,40:Skin "
        "23:Mouth 26:Gem 27,33,34,48:Metal 29:Gold 30:Eyes 42,43,44,45,46:~Far model",
}
LABELS[26] = LABELS[14]   # Nana's are Popo's

# What only one costume has, or has otherwise: (fighter, costume) -> its own surfaces' numbers in that costume. The rest
# of a costume is found in the first one by its joints and its pictures (materials.cpp, match).
COSTUME_LABELS = {
    (7, 1): "9:~Eyes",                                                     # Luigi's white: other eyes
    (10, 1): "1:~Eyes", (10, 2): "1:~Eyes", (10, 3): "1:~Eyes",            # Mewtwo
    (11, 1): "13:Socks 15:Shoes", (11, 2): "13:Socks", (11, 3): "13:Socks",   # Ness
    (12, 1): "1,2,22,31,33,39:Dress 4,38,53:Gems 7:~Eyes 32:Skin 23:~Far model",   # Peach as Daisy
    (12, 2): "6:Gems 26:~Far model", (12, 3): "6:Gems 26:~Far model", (12, 4): "6:Gems 26:~Far model",
    (13, 1): "10,11,12:Hat", (13, 2): "10,11:Hat", (13, 3): "10,11:Hat",   # Pikachu's hats
    (16, 1): "43:Visor", (16, 3): "35:Suit",                               # Samus
    (18, 1): "36:Tabard", (18, 2): "36:Tabard", (18, 3): "36:Tabard", (18, 4): "12:Dress 36:Tabard",   # Zelda
    (24, 1): "10,11:Scarf", (24, 2): "0,1,2,3,4,16:Goggles 5,6:Scarf", (24, 3): "2,4,6,8,10,22:Backpack 12,13,14:Scarf",   # Pichu
}

STUFF = {
    "Clothes": "Suit Boots Pads Belt Gloves Helmet Tie Pants Scarf Jacket Overalls Shirt Hat Shoes Tunic Cap Tights Leather Gauntlets "
               "Cape|Cape lining|Cuffs Trim Shorts Socks Backpack Dress Parka|Fur trim|Mittens Coat Band Headband Sleeves Sash Tabard "
               "Cloth Wraps Saddle Feet Soles Buttons Headset Cleats Goggles|Jacket lining|Flight suit",
    "Armor": "Armor|Chest armor|Waist armor|Joints Plates Shell Bands Spikes Cannon Visor",
    "Fur": "Fur Feathers",
    "Skin": "Skin Body Belly Muzzle Tail Beak Nose Horns Spines",
    "Hair": "Hair Mustache",
    "Eyes": "Eyes",
    "Mouth": "Mouth Teeth",
    "Metal": "Metal Gold Gem Gems Tiara Buckle Earring Crown",
    "Gear": "Sword Shield Sheath Hammer",
    "Other": "Face|Far model",
}


def stuff_of():
    out = {}
    for stuff, names in STUFF.items():
        for chunk in names.split("|"):
            parts = chunk.split(" ")
            # "Cape|Cape lining|Cuffs Trim": a name with a space stands alone between bars
            if " " in chunk and chunk in ("Cape lining", "Fur trim", "Chest armor", "Waist armor", "Far model", "Jacket lining", "Flight suit"):
                out[chunk] = stuff
            else:
                for p in parts:
                    out[p] = stuff
    return out


def parse(text):
    import re
    rows = []
    for m in re.finditer(r"([\d,]+):(~?)([A-Z][A-Za-z ]*?)(?= \d|$)", text):
        for n in m.group(1).split(","):
            rows.append((int(n), m.group(3), bool(m.group(2))))
    return sorted(rows)


def main():
    stuff = stuff_of()
    print("// Made by tools/cosmetics/material_labels.py: do not edit. {fighter, costume (-1: by the first one's numbers), surface, name, stuff, mixed}")
    for (fighter, costume), text in sorted([((f, -1), t) for f, t in LABELS.items()] + list(COSTUME_LABELS.items())):
        seen = set()
        for n, name, mixed in parse(text):
            assert n not in seen, (fighter, costume, n)
            seen.add(n)
            assert name in stuff, (fighter, costume, name)
            print('{%d, %d, %d, "%s", Stuff::%s, %s},' % (fighter, costume, n, name, stuff[name], "true" if mixed else "false"))


if __name__ == "__main__":
    main()
