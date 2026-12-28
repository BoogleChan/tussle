#!/usr/bin/env python3
"""Cosmetics: what every pixel of every fighter's stock icon and portrait is the picture of (docs/cosmetics-2026-12-22.md,
"Stock icons by what they show", "Portraits by what they show"), written to src/port/runtime/cosmetics/icon_labels.inc
and portrait_labels.inc.

An icon is a drawing of the fighter, 24 by 24 in at most 15 colours, so nothing on the disc says which pixel is the cap.
Two things say it here. The fighter's vanilla costumes are compared: an icon colour that changes from costume to costume
as one of the model's materials does (materials.h) is that material. And what that can't tell (the things no costume
changes, the icons painted in a costume's theme instead of from its model) is given by looking, in OVERRIDES below.

A portrait is the model itself drawn, 136 by 188, the same picture in every costume: each pixel is compared on its own,
and PORTRAIT_OVERRIDES says, by boxes, what the costumes can't (a white glove from the white of an eye).

  python tools/cosmetics/icon_labels.py <folder of the disc's files> [folder for a page to look at [main.dol]]

It builds tools/cosmetics/icon_dump.cpp with g++ and runs it. The .inc holds names and letters only, nothing of the
disc's; the page (index.html, every icon beside what each of its pixels was labelled) holds the disc's own icons: write
it to a folder that is never committed (validation/ is ignored). With main.dol the page also shows the check: every
fighter's model, icon and portrait with each material painted a colour of its own (src/port/tests/cosmetics/coverage/
icon_render.cpp, built with the coverage check's objects), so a part of an icon that follows the wrong thing is seen.

SPDX-License-Identifier: GPL-2.0-or-later
"""
import json
import math
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ProcessPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
PORT = os.path.normpath(os.path.join(HERE, "..", "..", "src", "port"))
OUT = os.path.join(PORT, "runtime", "cosmetics", "icon_labels.inc")
OUT_PORTRAITS = os.path.join(PORT, "runtime", "cosmetics", "portrait_labels.inc")
FIGHTERS = ["Captain Falcon", "Donkey Kong", "Fox", "Mr. Game & Watch", "Kirby", "Bowser", "Link", "Luigi", "Mario", "Marth", "Mewtwo",
            "Ness", "Peach", "Pikachu", "Popo", "Jigglypuff", "Samus", "Yoshi", "Zelda", "Sheik", "Falco", "Young Link", "Dr. Mario",
            "Roy", "Pichu", "Ganondorf"]
LETTERS = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"

# By looking. Per fighter (or (fighter, costume) for an icon drawn differently in that costume), rules in order, the later
# over the earlier: (colour of the first costume's icon or "*" for any, material, [box x0, y0, x1, y1 inclusive]).
# Material "": nothing a skin changes (the outline, a thing no material stands for).
def _all(material, *colours, box=None):
    return [(c, material) + ((box,) if box else ()) for c in colours]


OVERRIDES = {
    # Captain Falcon: his helmet and its crest, the visor, his face.
    0: _all("Helmet", "B52939", "E7526B", "7B0000", "FF7B73", "420800") + _all("Skin", "CEAD5A", "EFC673", "FFFFAD", "FFDE8C", "A58C42", "846331", "FFFFFF", "FFF710")
       + _all("Gold", "FFF710", "CEAD5A", "EFC673", "FFFFAD", "FFDE8C", "846331", box=(0, 0, 23, 8))
       + _all("Visor", "000000", "6B6B6B", box=(3, 9, 18, 13)) + [("000000", "Visor", (4, 14, 8, 14))],
    # Donkey Kong: fur, the face's skin, eyes, teeth.
    1: _all("Fur", "6B2910", "100000", "390800", "845A29") + _all("Skin", "FFFF8C", "F7D663", "D69439", "A57B31", "FFFFB5", "FFF7EF", "D6AD52")
       + [("845A29", "Skin", (0, 14, 23, 23))] + _all("Teeth", "CEC6BD", "B59C94") + _all("Eyes", "8C7B7B", "424231")
       + _all("Eyes", "100000", "CEC6BD", "B59C94", "FFF7EF", box=(5, 11, 17, 13)) + _all("Teeth", "FFF7EF", "8C7B7B", box=(2, 18, 17, 20))
       + _all("Mouth", "424231", "100000", box=(1, 18, 5, 19)),
    # Fox: fur, the headset, an eye.
    2: _all("", "523108") + _all("Fur", "F7B521", "BD7B08", "7B5218", "CEAD63", "FFFFF7", "FFF7A5", "E7CE7B", "DED6B5")
       + _all("Headset", "9C8C73", "ADA59C", "7B6B52", "7B847B", "4A4A39", "9CCED6") + _all("Eyes", "4A4A39", "7B847B", "9CCED6", "7B6B52", box=(10, 12, 13, 13)),
    # Kirby: the body, the face drawn on it.
    4: _all("Body", "FFCEDE", "FFC6D6", "84525A", "FFB5CE", "F7A5B5", "E7949C", "FFD6EF", "FFEFF7") + _all("Face", "080829", "736B84", "FF84CE")
       + [("FFEFF7", "Face", (7, 4, 9, 6)), ("FFEFF7", "Face", (14, 4, 16, 6)), ("E72108", "Mouth")],
    # Bowser: the head's green (the shell's material), hair, muzzle, horns (the belly's and the spikes' material), eyes.
    5: _all("Shell", "215210", "52BD00") + _all("", "213110", "735210", "A5B56B") + _all("Muzzle", "DEEF6B", "E7FF9C", "FFBD31", "F7DE52", "947B21", "C6AD42")
       + _all("Hair", "D62118", "EF7318", "521808") + [("E7FFE7", ""), ("E7FFE7", "Belly", (0, 0, 23, 5)), ("521808", "Mouth", (0, 16, 23, 23)), ("D62118", "Eyes", (9, 9, 17, 10))],
    # Link: cap, hair, face, an eye.
    6: _all("Cap", "004A00", "188C18", "106B08", "42AD42", "103110") + _all("Hair", "C67B08", "FFB521", "FFCE42", "D6A54A", "A58C42", "846B18", "523908")
       + _all("Skin", "FFDE63", "FFFFA5") + _all("Skin", "A58C42", "D6A54A", box=(8, 14, 17, 20)) + [("103110", "Eyes", (12, 11, 16, 13))],
    # Luigi: hat, face, hair, mustache, an eye.
    7: _all("Hat", "084A08", "089C00", "10D621", "31EF42", "FFFFFF") + _all("Skin", "FFD66B", "FFFF8C", "DEAD5A", "DE8429", "9C6B31") + [("4A2910", "Hair"), ("080000", "")]
       + [("FFFFFF", "Skin", (0, 9, 23, 23))] + _all("Mustache", "080000", "4A2910", box=(11, 17, 15, 22)) + [("080000", "Hair", (4, 17, 7, 20)), ("080000", "Hair", (7, 10, 10, 16))]
       + _all("Eyes", "080000", "FFFFFF", box=(11, 11, 16, 15)) + _all("Eyes", "52ADEF", "525AD6"),
    # Mario: hat, face, hair, mustache, an eye, the shirt's collar.
    8: _all("Hat", "CE1010", "EF1818", "A51010", "FF5A63", "FFFFFF") + _all("Skin", "FFAD6B", "E79C52", "FFC67B", "D67B39", "FFE79C", "A55A29") + [("421008", "")]
       + _all("Hat", "FFAD6B", "FFC67B", "E79C52", box=(6, 1, 15, 7)) + [("FFFFFF", "Skin", (0, 9, 23, 23))]
       + _all("Hair", "A55A29", "D67B39", "E79C52", box=(15, 19, 21, 22)) + [("421008", "Mustache", (8, 17, 12, 17)), ("421008", "Mustache", (2, 18, 12, 18)), ("421008", "Mustache", (6, 19, 11, 19))]
       + [("421008", "Hair", (14, 9, 16, 10))] + _all("Eyes", "421008", "FFFFFF", box=(9, 10, 14, 14)) + _all("Eyes", "6394DE", "214ABD")
       + _all("Shirt", "EF1818", "FF5A63", box=(4, 19, 7, 20)),
    # Marth: hair, face, eyes, the cape's collar.
    9: _all("Hair", "102942", "39739C", "29526B", "529CD6", "316B84", "94BDEF", "4A7BA5") + _all("Skin", "FFF7C6", "BD9C6B", "947B5A", "E7BD84", "FFDEA5")
       + [("5A5242", ""), ("5A5242", "Eyes", (0, 8, 23, 12))] + _all("Cape", "529CD6", "39739C", box=(0, 19, 10, 23)),
    # Mewtwo: all skin, an eye.
    10: _all("Skin", "FFFFFF", "EFF7F7", "DED6FF", "ADA5DE", "C6BDEF", "9C94B5", "EFE7FF", "736B8C") + _all("", "312942", "4A4A4A") + [("C642DE", "Eyes")],
    # Ness: cap, face, hair, eyes.
    11: _all("Cap", "A50800", "C60800", "E71008", "4A4273", "5A5284") + _all("Skin", "F7B573", "F7E79C", "E7945A", "F7D68C", "FFEFAD", "946342") + [("393129", "")]
        + [("393129", "Hair", (9, 6, 17, 8)), ("393129", "Eyes", (9, 10, 10, 11)), ("393129", "Eyes", (16, 11, 17, 12))],
    # Peach: crown, hair, face, eyes, lips.
    12: _all("Hair", "DEBD00", "FFF74A", "FFDE08", "C69C00", "8C6B00", "845A00", "AD8C5A") + _all("Skin", "FFFFEF", "EFDEC6", "D6BD94") + [("424239", "")]
        + [("FF2973", "Crown"), ("FFFFEF", "Crown", (0, 0, 23, 5)), ("FFFFEF", "Hair", (0, 6, 23, 12)), ("FF2973", "Mouth", (9, 19, 14, 21))]
        + _all("Eyes", "4284EF", "0010A5") + [("4284E7", "Gems")],
    # Pikachu: fur; a hat in the other costumes.
    13: _all("", "424218", "423918", "393910", "213900", "524A18", "524218", "4A4210", "394200") + _all("Fur", "FFFFC6", "FFF7C6"),
    (13, 1): [("FF0000", "Hat"), ("E77B5A", "Hat"), ("FF0000", "Fur", (0, 18, 23, 23)), ("E77B5A", "Fur", (0, 18, 23, 23))],
    (13, 2): _all("Hat", "084AFF", "528CE7"),
    (13, 3): _all("Hat", "00D600", "006B00"),
    # Popo: the hood's ring (the fur trim, though the vanilla icons paint it in the parka's colour), the face.
    14: _all("Fur trim", "736B9C", "BDBDF7", "A594CE", "E7E7FF", "DED6FF") + _all("Face", "CE8C4A", "FFBD63", "FFE784", "E7A552", "F78473", "9C6331") + [("392939", "")]
        + [("E7E7FF", "Face", (6, 9, 18, 19)), ("CE2121", "Mouth"), ("392939", "Face", (9, 10, 10, 13)), ("392939", "Face", (14, 10, 15, 13))],
    # Jigglypuff: body and eyes; what it wears is no material of the costume.
    (15, 0): _all("Body", "EFB5C6", "FFFFFF", "C68C9C", "FFE7EF", "DEA5AD", "B56B84", "6B4A4A", "FFC6CE") + _all("Eyes", "009473", "29CEBD", "6BF7DE", "005A42") + [("212121", "")],
    (15, 1): _all("Body", "EF9494", "FFDEDE", "C66B6B", "FFBDBD", "DE8C84", "B5525A", "6B4239", "FFA5A5") + _all("Eyes", "009473", "29CEBD", "6BF7DE", "005A42") + _all("", "FF1000", "211818"),
    (15, 2): _all("Body", "D6ADDE", "E7EFFF", "A58CC6", "E7DEF7", "C6A5CE", "9473B5", "525A7B", "E7BDDE") + _all("Eyes", "009C94", "21D6CE", "63FFE7", "006B63") + _all("", "0042FF", "183152"),
    (15, 3): _all("Body", "8C9C6B", "F7FFF7", "63734A", "94CE94", "5A5A31", "739452", "9CB56B") + _all("Eyes", "10EF8C", "00B563") + _all("", "007331", "004208", "213910", "082908"),
    (15, 4): _all("Body", "F7BD8C", "FFFFFF", "FFF7E7", "B56318", "D69C39", "FFD69C") + _all("Eyes", "008408", "08D684", "52FFC6") + _all("", "6B5A00", "FFFF00", "524200", "000800", "000000"),
    # Samus: the helmet (the chest's red), the visor, the vents.
    16: _all("Chest armor", "FF0000", "E70000", "A50800", "CE0000", "630808", "FF9C8C") + _all("Visor", "7BA552", "738C7B", "636B6B", "524A39")
        + _all("Joints", "4A5A5A", "A5ADB5", "293942") + _all("", "FFFFF7", "422929"),
    # Yoshi: skin, the eyes' white, the white of the cheek, a shoe.
    17: _all("Skin", "00B500", "008400", "00C608", "00A500", "08DE10", "106310", "21EF29", "39FF39") + [("183118", "")] + _all("Belly", "FFFFFF", "C6DECE", "9CADA5")
        + _all("Eyes", "FFFFFF", "C6DECE", "9CADA5", box=(12, 1, 22, 11)) + [("183118", "Eyes", (16, 6, 19, 9)), ("FF2910", "Shoes")],
    # Zelda: hair, face and ears, eyes, the dress's collar, the gem on her brow.
    18: _all("Hair", "FFB500", "FFDE00", "FFF718", "F78C29", "D66B00", "FFCE00", "948463", "5A4221") + _all("Skin", "FFFFCE", "FFFFFF", "FFDEAD", "C6BDAD") + [("292910", "")]
        + [("FF8CE7", "Dress"), ("FF8CE7", "Gem", (7, 6, 9, 8)), ("8C94FF", "Eyes")],
    # Sheik: the wraps on her head, the cloth over her mouth, hair, the skin around the eyes, the suit's collar.
    19: _all("Cloth", "94A5B5", "9CB5C6", "638494", "C6D6DE", "FFFFFF", "395A6B", "314252") + _all("Suit", "395A6B", "314252", box=(0, 17, 23, 23))
        + _all("Wraps", "94A5B5", "9CB5C6", "638494", "C6D6DE", "FFFFFF", "395A6B", "314252", box=(0, 0, 23, 8))
        + _all("Hair", "FFEF42", "FFBD00", "EF9400", "F7CE18", "BD9410", "AD6300", "9C4200") + _all("Skin", "AD6300", "9C4200", box=(9, 10, 16, 16))
        + [("FFFFFF", "Hair", (0, 8, 23, 15)), ("102139", "")],
    # Falco: feathers and the red around the eye, the beak, an eye, the jacket's collar.
    20: _all("Feathers", "5A5AA5", "636BD6", "73A5F7", "394284", "7B84EF", "6BBDF7", "A51018", "DE4252") + _all("Beak", "FFF7C6", "E7C673", "B57B39", "7B3910", "521808")
        + [("D6CECE", "Jacket"), ("292939", "")] + _all("Eyes", "FFF7C6", "521808", "6BBDF7", "B57B39", box=(8, 6, 12, 10)),
    # Young Link: cap, hair, face, eyes.
    21: _all("Cap", "004A00", "188C18", "29A521", "106B08", "31C631") + _all("Hair", "C67B08", "FFB521", "FFCE42") + _all("Skin", "FFDE63", "FFF784", "D6A54A")
        + _all("", "846B18", "523908", "000000") + [("FFCE42", "Skin", (0, 13, 23, 23)), ("FFDE63", "Hair", (0, 0, 23, 8))]
        + _all("Eyes", "004A00", "000000", "8C9CD6", box=(3, 13, 13, 17)),
    # Dr. Mario: the head mirror, hair, face, mustache, eyes, the coat's collar.
    22: _all("Hair", "523108", "946329", "734221", "391000", "AD8463") + [("391000", "Mustache", (8, 17, 19, 20))] + _all("Skin", "FFB54A", "FFEF94", "FFDE63", "FF9C31", "CE8431")
        + [("FFFFFF", "Coat"), ("CEBDAD", "Metal")] + _all("Metal", "FFFFFF", "CEBDAD", "AD8463", box=(9, 0, 17, 7)) + [("FFFFFF", "Eyes", (9, 10, 19, 15))]
        + _all("Eyes", "52ADEF", "2142CE", "18105A"),
    # Roy: hair, face, the headband, eyes, the tunic's collar.
    23: _all("Hair", "210000", "5A0000", "730000", "420000", "B52121") + _all("Skin", "FFA539", "FFFF8C", "FFDE52", "632918", "8C4A31", "FFFFDE")
        + _all("Eyes", "295A8C", "8CB5CE", "000052") + _all("Headband", "295A8C", "8CB5CE", box=(3, 8, 7, 12)) + _all("Headband", "295A8C", "8CB5CE", box=(13, 8, 17, 12))
        + _all("Tunic", "295A8C", "8CB5CE", box=(11, 20, 18, 23)),
    # Pichu: fur and its pink cheeks, eyes; what each costume adds.
    (24, 0): _all("Fur", "FFFF42", "FFE700", "BDB521", "E7D629", "9C9421", "FFBDFF", "DE6B94") + [("396384", "Eyes")] + _all("", "736B18", "4A4A18", "212118"),
    (24, 1): _all("Fur", "FFCE21", "FFAD00", "E78400", "FFA508", "C65A00", "FFA5F7", "FF4284") + _all("Scarf", "CE0000", "FF0000", "FF4A4A") + [("4A3963", "Eyes")] + _all("", "943900", "632100", "390000"),
    (24, 2): _all("Fur", "C6E773", "C6C629", "9CB55A", "5A944A", "39634A", "CEA5FF", "8C4ABD") + _all("Goggles", "1018AD", "5231FF", "94B5FF") + _all("", "082939", "184239", "000839"),
    (24, 3): _all("Fur", "D6F773", "ADD642", "94C610", "8CB510", "FFCEFF", "CE7373") + [("086363", "Eyes")] + _all("", "317308", "104A08", "082910"),
    # Ganondorf: hair, face, the gem on his brow, the gold at his collar.
    25: _all("Hair", "8C2900", "6B1000", "521000", "A54A29") + _all("Skin", "84846B", "C6AD6B", "9C845A", "635231", "846339", "C6DECE") + _all("Gold", "EFA521", "EFD66B")
        + _all("Gem", "EFA521", "EFD66B", box=(15, 8, 18, 12)) + _all("", "212118", "424231"),
}


# The portraits, by looking: where the costumes can't tell two things of one colour apart (a white glove from the white of
# an eye). Per fighter (or (fighter, costume)), in order: (the material the comparison gave or "*" for any, the material
# it is, the box x0, y0, x1, y1 inclusive). "": nothing a skin changes.
def _to(material, box, *was, like=None):
    return [(w, material, box, like) for w in (was or ("*",))]


# In order, the later over the earlier: (the material the comparison gave or "*" for any, the material it is, the box,
# and with `like` only the pixels about one of those colours: an eye in a face, not the square around it).
_PEACH_GOLD = [("F6B81D", 38), ("C68C10", 36), ("9C6B08", 34), ("FFE080", 32), ("E7A510", 38), ("FFD040", 36)]
_ZELDA_GOLD = [("D6A520", 40), ("F0C840", 40), ("9C7010", 36), ("FFE680", 36), ("B88818", 38), ("6B4A08", 30)]
_WHITE = [("E0E0E0", 28), ("B5B5B5", 28), ("FFFFFF", 28), ("8C8C8C", 25)]
_ALL = (0, 0, 135, 187)

PORTRAIT_OVERRIDES = {
    # Captain Falcon: the visor, the crest on his helmet, his chest under the scarf, the arm's pad, the belt and its buckle.
    0: _to("Visor", (86, 22, 120, 33), "Skin", "Other parts") + _to("Gold", (85, 2, 118, 22), "Gloves") + _to("Suit", (70, 66, 125, 84), "Pads", "Gloves")
       + _to("Pads", (0, 62, 48, 102), "Gloves") + _to("Pads", (34, 26, 52, 52), "Belt", "Boots") + _to("Belt", (52, 122, 104, 150), "Skin", "Pads"),
    # Donkey Kong: his skin is the colour of his eyes' brown; the eyes themselves.
    1: _to("Skin", _ALL, "Eyes") + _to("Eyes", (104, 60, 126, 78), like=[("FFFFFF", 30), ("000000", 30)]),
    # Fox: the blaster is no part of the costume; the white of his fur is the jacket's and the pants', the headset's grey
    # the gloves' and the boots'.
    2: _to("", (0, 60, 58, 140)) + _to("Fur", (56, 0, 126, 76), "Jacket", "Flight suit", "Boots", "Mouth") + _to("Headset", (56, 0, 126, 76), "Gloves", "Belt", "Other parts")
       + _to("Mouth", (86, 68, 112, 82), "Scarf") + _to("Gloves", (55, 78, 135, 139), "Headset") + _to("Boots", (40, 140, 135, 187), "Headset") + _to("Jacket", (58, 78, 135, 135), "Nose"),
    # Kirby: the shade under and beside the body, the far foot, the light in his eyes.
    4: _to("Body", (30, 115, 135, 165), "Face") + _to("Body", (25, 85, 60, 135), "Face") + _to("Feet", (110, 125, 135, 187), "Mouth") + _to("Face", (55, 45, 125, 80), "Other parts"),
    # Bowser: the hair, the muzzle, a hand.
    5: _to("Hair", (30, 15, 80, 80), "Muzzle", "Other parts") + _to("Hair", (30, 80, 52, 110), "Muzzle", "Other parts") + _to("Hair", (15, 30, 40, 80), "Muzzle")
       + _to("Muzzle", (53, 81, 100, 140), "Horns", "Other parts") + _to("Muzzle", (20, 96, 100, 140), "Horns", "Other parts") + _to("Skin", (10, 125, 70, 160), "Other parts"),
    # Link: the cap and the tunic are one green; what is drawn on the shield; the light and shade of his face and hair.
    6: _to("Cap", (30, 0, 135, 58), "Belt") + _to("Tunic", (0, 59, 135, 187), "Belt") + _to("Cap", (0, 0, 60, 90), "Tunic") + _to("Cap", (60, 0, 135, 45), "Tunic")
       + _to("Shield", (0, 60, 90, 187), "Eyes") + _to("Shield", (0, 58, 88, 112), "Sword", "Sheath", "Leather", "Tights")
       + _to("Skin", (90, 30, 128, 72), "Sword") + _to("Hair", (88, 5, 130, 60), "Leather", "Sword", "Sheath") + _to("Tights", (95, 150, 135, 187), "Sheath") + _to("Tunic", (0, 100, 135, 187), "Cap"),
    # Luigi: the cap and the shirt are one green; the emblem, the eyes, the nose's shine, the buttons, a sideburn, the mustache.
    7: _to("Shirt", (0, 76, 135, 187), "Hat") + _to("Hat", (40, 0, 135, 47), "Shirt") + _to("Hat", (95, 8, 125, 35), "Gloves", "Eyes")
       + _to("Eyes", (84, 40, 116, 64), "Hat") + _to("Skin", (100, 52, 120, 68), "Buttons") + _to("Buttons", (55, 120, 82, 142), "Skin") + _to("Buttons", (95, 112, 118, 134), "Skin")
       + _to("Hair", (55, 48, 72, 76), "Shirt") + _to("Mustache", (66, 66, 112, 92), "Eyes", "Shoes"),
    # Mario: the cap and the shirt are one red; the emblem, the gloves, the mustache, the shade under his chin.
    8: _to("Shirt", (0, 64, 135, 187), "Hat") + _to("Hat", (92, 4, 124, 34), "Eyes", "Gloves") + _to("Gloves", (15, 8, 66, 74), "Eyes", "Overalls", "Hat")
       + _to("Gloves", (120, 112, 135, 160), "Eyes") + _to("Mustache", (62, 54, 114, 70), "Eyes", "Shoes", "Buttons", "Hair") + _to("Skin", (100, 76, 120, 100), "Hair"),
    # Marth: the light in his hair and the strands beside his face; his eyes; the shade on his neck; a glove.
    9: _to("Hair", (65, 0, 125, 45), "Eyes") + _to("Eyes", (84, 36, 116, 48), "Gold") + _to("Hair", (60, 0, 130, 70), "Gold") + _to("Hair", (84, 26, 116, 42), "Sheath")
       + _to("Skin", (84, 43, 114, 80), "Sheath") + _to("Gloves", (15, 150, 58, 187), "Cape"),
    # Mewtwo: his skin is the colour of his eyes' white; the eye itself.
    10: _to("Skin", _ALL, "Eyes") + _to("Eyes", (95, 48, 115, 64), like=[("A837CA", 40), ("C642DE", 40), ("6E2A8A", 35)]),
    # Ness: the cap is the shoes' red; his eyes; the shirt's yellow stripes are his skin's colour; the shade around his hair.
    11: _to("Cap", (30, 0, 135, 50), "Shoes") + _to("Eyes", (60, 48, 125, 78), "Hair", "Backpack") + _to("Skin", (40, 25, 135, 92), "Backpack")
        + _to("Shirt", (56, 100, 102, 150), "Backpack", "Skin") + _to("Shirt", (100, 128, 122, 142), "Skin") + _to("Shoes", (30, 150, 60, 187), "Cap"),
    # Peach: everything golden but her crown and brooch is her hair; her face; the dress's collar; the gloves.
    12: _to("Eyes!", (60, 54, 75, 74), "Eyes") + _to("Eyes!", (79, 52, 94, 72), "Eyes")
        + [rule for box in ((0, 18, 135, 94), (0, 94, 58, 187), (98, 94, 135, 187)) for rule in _to("Hair", box, "Skin", "Eyes", "Gloves", "Dress", "Gems", "Gold", "Other parts", like=_PEACH_GOLD)]
        + _to("Hair", (0, 18, 135, 94), "Eyes", "Gold", "Other parts")
        + _to("Hair", (54, 44, 94, 94), "Skin", "Gloves", "Dress", "Gems")
        + _to("Skin", (54, 44, 94, 94), "Hair", like=[("FFE8D0", 24), ("FFF0E8", 24), ("F8D0B0", 28), ("EDC4A3", 28), ("E0A888", 28), ("D09878", 26), ("E08080", 30), ("C05060", 28)])
        + _to("Eyes", _ALL, "Eyes!")
        + _to("Dress", (50, 94, 100, 116), "Skin")
        + _to("Gloves", (84, 86, 132, 130), "Eyes", "Other parts", "Skin") + _to("Gloves", (86, 88, 118, 122), "Dress", like=[("F0F0F0", 30), ("D0D0D8", 30), ("A8A8B0", 28)])
        + _to("Gloves", (52, 138, 74, 176), "Skin", "Hair") + _to("Gloves", (95, 135, 135, 187), "Gold", "Skin"),
    # Pikachu: the eyes; the black of an ear's tip is nothing of the costume.
    13: _to("Eyes", (60, 35, 128, 68), "Nose") + _to("", (38, 0, 56, 12), "Nose"),
    # The Ice Climbers: Nana, on the left, is another fighter; Popo's parka, hood, eye, mitten and boots.
    14: _to("", (0, 0, 84, 187)) + _to("Parka", (88, 92, 135, 152), "Other parts") + _to("Fur trim", (85, 0, 135, 88), "Other parts", "Parka")
        + _to("Face", (112, 40, 128, 62), "Fur trim") + _to("Fur trim", (84, 150, 135, 187), "Face") + _to("Fur trim", (84, 150, 135, 187), "Parka", like=_WHITE)
        + _to("Mittens", (84, 112, 100, 142), "Face"),
    # Jigglypuff: the lines of the curl and the cheek are the body's; only what is the eyes' colour is an eye. What it
    # wears in a costume (a flower, a bow, a band, a crown) is no material of the costume.
    15: _to("Body", _ALL, "Other parts")
        + _to("Eyes!", (60, 50, 135, 140), like=[("00947B", 45), ("29CEBD", 45), ("6BF7DE", 40), ("005A42", 40), ("10EF8C", 40), ("00B563", 40), ("008408", 40), ("21D6CE", 40), ("08D684", 40)])
        + _to("Body", _ALL, "Eyes") + _to("Eyes", _ALL, "Eyes!"),
    (15, 1): _to("", (80, 0, 135, 32), "Mouth", "Body"),
    (15, 2): _to("Mouth!", (108, 102, 128, 122), "Mouth") + _to("", _ALL, "Mouth") + _to("Mouth", _ALL, "Mouth!"),
    (15, 3): _to("", _ALL, "Body", like=[("007331", 40), ("00A040", 40), ("004208", 35)]),
    (13, 1): _to("Hat", (60, 0, 110, 30), "Eyes"),
    (24, 2): _to("Goggles", (0, 30, 135, 75), "Scarf") + _to("Scarf", (30, 115, 135, 187), "Goggles"),
    # Yoshi: the eyes' white, the belly, the saddle.
    17: _to("Eyes", (48, 18, 75, 50), "Belly", "Saddle") + _to("Belly", (50, 68, 92, 108), "Saddle") + _to("Saddle", (40, 105, 88, 146), "Other parts", "Belly", "Spines")
        + _to("Belly", (30, 146, 90, 170), "Saddle"),
    # Zelda: the gold on her shoulders, chest and brow; her eye; the dark along her hair; her neck; her arms; the skirt.
    18: [rule for box in ((92, 62, 135, 104), (56, 82, 100, 102), (28, 100, 40, 128), (38, 93, 52, 128), (50, 88, 62, 128), (60, 84, 72, 128)) for rule in _to("Gold", box, like=_ZELDA_GOLD)]
        + _to("Eyes", (90, 42, 100, 52), "Tabard") + _to("Skin", (80, 30, 112, 70), "Tabard") + _to("Hair", (0, 0, 60, 135), "Eyes") + _to("Hair", (0, 50, 27, 135), "Tabard")
        + _to("Skin", (58, 58, 90, 86), "Gloves", "Tabard") + _to("Gloves", (40, 118, 135, 150), "Tights") + _to("Dress", (55, 150, 135, 187), "Gloves"),
    # Falco: the light on his beak; the vest's edge.
    20: _to("Beak", (70, 45, 135, 82), "Jacket") + _to("Jacket", (90, 85, 135, 130), "Beak"),
    # Young Link: the cap is the tunic's green and has light on it; the shade in his hair is his eyes' brown; his eyes;
    # the shield; the quiver; the boots.
    21: _to("Cap", (40, 0, 135, 47), "Tunic") + _to("Cap", (60, 0, 125, 24), "Skin", "Hair") + _to("Hair", (55, 0, 125, 62), "Belt", "Leather", "Sheath") + _to("Shield", (20, 55, 62, 160), "Sword", "Eyes")
        + _to("Hair", (55, 22, 125, 62), "Eyes") + _to("Eyes", (72, 44, 108, 58), like=[("294875", 40), ("141514", 22), ("C1C2C3", 22)])
        + _to("Skin", (85, 40, 125, 80), "Sheath", "Shield") + _to("Hair", (85, 40, 125, 80), "Belt") + _to("Sheath", (114, 50, 135, 88), "Skin", "Eyes")
        + _to("Skin", (55, 140, 135, 187), "Sheath") + _to("Boots", (30, 168, 135, 187), "Eyes"),
    # Dr. Mario: the mustache, the white of the eyes, the light in his hair, an ear.
    22: _to("Mustache", (70, 66, 120, 94), "Metal", "Shoes", "Eyes", "Hair") + _to("Eyes", (72, 44, 122, 66), "Metal") + _to("Skin", (55, 30, 130, 100), "Other parts")
        + _to("Hair", (45, 10, 95, 45), "Skin") + _to("Skin", (112, 45, 135, 85), "Metal") + _to("Gloves", (95, 138, 120, 156), "Shoes"),
    # Roy: his face is the gold's colour; the headband.
    23: _to("Skin", (86, 36, 114, 68), "Gold") + _to("Headband", (86, 30, 114, 44), "Tunic"),
    # Ganondorf: his hair; his face; the dark of his armor.
    25: _to("Hair", (25, 8, 74, 38), "Other parts", "Metal") + _to("Hair", (44, 38, 62, 46), "Other parts", "Metal") + _to("Skin", (18, 36, 52, 66), "Trim", "Metal", "Other parts")
        + _to("Armor", _ALL, "Other parts", "Metal"),
}


def lum(c):
    return 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2]


def drawn_unlike(a, b):
    """pictures.cpp's: the hue's direction counts, how strong or light it is counts little."""
    la, lb = lum(a), lum(b)
    dot = sum((a[k] - la) * (b[k] - lb) for k in range(3))
    na = math.sqrt(sum((a[k] - la) ** 2 for k in range(3)))
    nb = math.sqrt(sum((b[k] - lb) ** 2 for k in range(3)))
    light = abs(la - lb)
    if na >= 26 and nb >= 26:
        return 110 * (1 - dot / (na * nb)) + 0.08 * light
    if na < 26 and nb < 26:
        return 0.3 * light + 0.3 * abs(na - nb)
    return 30 + 0.5 * abs(na - nb) + 0.08 * light


def unlike(a, b, light):
    """colour_groups.h's."""
    la, lb = lum(a), lum(b)
    d = 0
    for k in range(3):
        e = ((a[k] - la) / (la + 40) - (b[k] - lb) / (lb + 40)) * 110 * min(1, (min(la, lb) + 30) / 90)
        d += e * e
    return math.sqrt(d + (light * (la - lb)) ** 2)


def rgb(text):
    return (int(text[0:2], 16), int(text[2:4], 16), int(text[4:6], 16))


def hexed(c):
    return "%02X%02X%02X" % tuple(int(round(v)) for v in c)


def read(disc, what="stock"):
    cosmetics = os.path.join(PORT, "runtime", "cosmetics")
    with tempfile.TemporaryDirectory() as tmp:
        exe = os.path.join(tmp, "icon_dump.exe" if os.name == "nt" else "icon_dump")
        subprocess.check_call(["g++", "-w", "-std=c++17", "-O2"] + (["-static"] if os.name == "nt" else []) + ["-I" + cosmetics, "-I" + os.path.join(PORT, "third_party"),
                               os.path.join(HERE, "icon_dump.cpp")] + [os.path.join(cosmetics, f) for f in ("skin.cpp", "places.cpp", "materials.cpp", "pictures.cpp")] + ["-o", exe])
        shares = [(0, 6), (7, 12), (13, 19), (20, 25)]   # side by side
        running = [subprocess.Popen([exe, disc, str(a), str(b), what], stdout=subprocess.PIPE, text=True) for a, b in shares]
        text = "".join(p.communicate()[0] for p in running)
        if any(p.returncode for p in running):
            raise SystemExit("icon_dump failed")
    return parse(text)


def parse(text):
    fighters = {}
    now = None
    for line in text.splitlines():
        w = line.split()
        if w[0] == "F":
            now = fighters[int(w[1])] = {"icons": {}, "tones": {}}
        elif w[0] == "I":
            data = bytes.fromhex(w[4]) if len(w) > 4 else b""
            now["icons"][int(w[1])] = (int(w[2]), int(w[3]), data)
        elif w[0] == "T":
            now["tones"].setdefault(int(w[1]), []).append({"material": w[2].replace("_", " "), "pixels": int(w[3]), "varies": w[4] == "1",
                                                           "vanilla": [None if v == "-" else rgb(v) for v in w[5:]]})
    return fighters


def solid(icon, p):
    return icon[2][p * 4 + 3] >= 128


def colour(icon, p):
    return tuple(icon[2][p * 4:p * 4 + 3])


def same_shape(a, b):
    return a[0] == b[0] and a[1] == b[1] and len(a[2]) == len(b[2]) and all(solid(a, p) == solid(b, p) for p in range(a[0] * a[1]))


def mean(icon, pixels):
    """Its lit colour, not the average with its shadows (pictures.cpp)."""
    s, total = [0.0, 0.0, 0.0], 0.0
    for p in pixels:
        c = colour(icon, p)
        weight = 0.25 + lum(c) / 255.0
        for k in range(3):
            s[k] += c[k] * weight
        total += weight
    return tuple(v / total for v in s)


def follow(seen, tone, which):
    """How unlike a drawn thing (its colour in each costume, None where the icon is drawn otherwise) and a tone are."""
    here = 0.6 * drawn_unlike(seen[which], tone["vanilla"][which]) + 0.4 * unlike(seen[which], tone["vanilla"][which], 0.22)
    others = [drawn_unlike(seen[k], tone["vanilla"][k]) for k in range(len(seen)) if k != which and seen[k] is not None and tone["vanilla"][k] is not None]
    return (0.5 * here + 0.5 * sum(others) / len(others)) if others else here, here, others


def guess(f, which):
    """Each pixel's material by the costumes alone: {pixel: name}."""
    icon = f["icons"][which]
    n = len(f["icons"])
    alike = [k == which or same_shape(icon, f["icons"][k]) for k in range(n)]
    by_colour = {}
    for p in range(icon[0] * icon[1]):
        if solid(icon, p):
            by_colour.setdefault(colour(icon, p), []).append(p)
    tones = [t for t in f["tones"].get(which, []) if t["material"] != "Far model" and which < len(t["vanilla"]) and t["vanilla"][which] is not None]
    most = max([t["pixels"] for t in tones] or [1])
    out = {}
    for c, pixels in by_colour.items():
        if lum(c) < 40 and max(c) < 68:
            continue                                     # the outline's colour, and what is as dark: by looking
        seen = [mean(f["icons"][k], pixels) if alike[k] else None for k in range(n)]
        varied = any(seen[k] is not None and drawn_unlike(seen[k], seen[which]) > 22 for k in range(n))
        best, name = 60.0, None
        for t in tones:
            d, _, others = follow(seen, t, which)
            if others and varied != t["varies"]:
                d += 30
            d += 5 * (1 - math.sqrt(t["pixels"] / most))
            if d < best:
                best, name = d, t["material"]
        if name:
            for p in pixels:
                out[p] = name
    return out


def labels(f, subject, which):
    icon = f["icons"][which]
    w = icon[0]
    out = guess(f, which)
    for key in (subject, (subject, which)):
        for rule in OVERRIDES.get(key, []):
            want, name = rule[0], rule[1]
            box = rule[2] if len(rule) > 2 else (0, 0, w - 1, icon[1] - 1)
            for p in range(w * icon[1]):
                x, y = p % w, p // w
                if not solid(icon, p) or not (box[0] <= x <= box[2] and box[1] <= y <= box[3]):
                    continue
                if want != "*" and hexed(colour(icon, p)) != want.upper():
                    continue
                if name:
                    out[p] = name
                else:
                    out.pop(p, None)
    return out


def check(f, which, grid):
    """The vanilla comparison: each labelled material's pixels in each costume beside the model's own colour there."""
    icon = f["icons"][which]
    lines = []
    by_name = {}
    for p, name in grid.items():
        by_name.setdefault(name, {}).setdefault(colour(icon, p), []).append(p)
    for name, colours in sorted(by_name.items()):
        tones = [t for t in f["tones"].get(which, []) if t["material"] == name]
        if not tones:
            lines.append((name, None, "no such material in this costume"))
            continue
        for k in sorted(f["icons"]):
            if k != which and not same_shape(icon, f["icons"][k]):
                continue
            # The largest of its colours stands for it.
            pixels = max(colours.values(), key=len)
            seen = mean(f["icons"][k], pixels)
            near = min((drawn_unlike(seen, t["vanilla"][k]), t) for t in tones if k < len(t["vanilla"]) and t["vanilla"][k] is not None) if any(k < len(t["vanilla"]) and t["vanilla"][k] is not None for t in tones) else None
            if near and near[0] > 40:
                lines.append((name, k, "icon %s, model %s" % (hexed(seen), hexed(near[1]["vanilla"][k]))))
    return lines


# ---- portraits: the model itself drawn, the same picture in every costume, so each pixel is compared on its own
def portrait_guess(f, which):
    """Each pixel's material by its colour in every costume: {pixel: name}. What is like nothing stays out.

    A pixel alone says little (a texture's grain, the blend at an edge), so how unlike each material it is is taken
    together with its neighbours' of about its colour, two pixels around: one thing is one material."""
    icon = f["icons"][which]
    w, h = icon[0], icon[1]
    n = len(f["icons"])
    alike = [k == which or same_shape(icon, f["icons"][k]) for k in range(n)]
    tones = [t for t in f["tones"].get(which, []) if t["material"] != "Far model" and which < len(t["vanilla"]) and t["vanilla"][which] is not None]
    names = sorted(set(t["material"] for t in tones))
    most = max([t["pixels"] for t in tones] or [1])
    known = {}                                           # a pixel's colours over the costumes: how unlike each material
    of = {}
    for p in range(w * h):
        if not solid(icon, p):
            continue
        seen = tuple(colour(f["icons"][k], p) if alike[k] else None for k in range(n))
        if seen not in known:
            varied = any(seen[k] is not None and drawn_unlike(seen[k], seen[which]) > 22 for k in range(n))
            best = {m: 80.0 for m in names}
            for t in tones:
                d, _, others = follow(seen, t, which)
                if others and varied != t["varies"]:
                    d += 30
                d += 5 * (1 - math.sqrt(t["pixels"] / most))
                if t["material"] == "Other parts":
                    d += 14                              # what no texture was named for: seldom what a portrait shows
                if d < best[t["material"]]:
                    best[t["material"]] = d
            known[seen] = [best[m] for m in names]
        of[p] = known[seen]
    out = {}
    count = len(names)
    for p, own in of.items():
        x, y = p % w, p // w
        c = colour(icon, p)
        total = [0.0] * count
        weight = 0.0
        for ny in range(max(0, y - 2), min(h, y + 3)):
            for nx in range(max(0, x - 2), min(w, x + 3)):
                q = ny * w + nx
                other = of.get(q)
                if other is None:
                    continue
                d = colour(icon, q)
                near = 1.0 if abs(c[0] - d[0]) + abs(c[1] - d[1]) + abs(c[2] - d[2]) < 48 else 0.25
                weight += near
                for i in range(count):
                    total[i] += near * other[i]
        i = min(range(count), key=total.__getitem__)
        if total[i] / weight < 50.0:
            out[p] = names[i]
    return out


def portrait_smooth(icon, grid, rounds=3, reach=2):
    """A pixel among others of another material is theirs (a texture's speck, the blend at an edge); what was like
    nothing takes its neighbours'."""
    w, h = icon[0], icon[1]
    for _ in range(rounds):
        new = dict(grid)
        for p in range(w * h):
            if not solid(icon, p):
                continue
            x, y = p % w, p // w
            votes = {}
            for ny in range(max(0, y - reach), min(h, y + reach + 1)):
                for nx in range(max(0, x - reach), min(w, x + reach + 1)):
                    v = grid.get(ny * w + nx)
                    if v:
                        votes[v] = votes.get(v, 0) + 1
            if not votes:
                continue
            top = max(votes, key=votes.get)
            own = grid.get(p)
            if own is None or votes.get(own, 0) * 3 < votes[top]:
                new[p] = top
        grid = new
    return grid


def portrait_thin(icon, grid):
    """What is nowhere three pixels thick, or a dozen pixels in all, is no thing of its own: the blend along an edge, a
    texture's grain. It goes to the material it touches most."""
    w, h = icon[0], icon[1]
    seen = set()
    for start in list(grid):
        if start in seen:
            continue
        name = grid[start]
        region, stack = [], [start]
        seen.add(start)
        while stack:
            p = stack.pop()
            region.append(p)
            x, y = p % w, p // w
            for q in ((p - 1) if x else -1, (p + 1) if x + 1 < w else -1, p - w, p + w):
                if 0 <= q < w * h and q not in seen and grid.get(q) == name:
                    seen.add(q)
                    stack.append(q)
        inside = set(region)
        thick = len(region) >= 12 and any(all((p + dy * w + dx) in inside for dy in (-1, 0, 1) for dx in (-1, 0, 1)) for p in region if 0 < p % w < w - 1)
        if thick:
            continue
        beside = {}
        for p in region:
            x = p % w
            for q in ((p - 1) if x else -1, (p + 1) if x + 1 < w else -1, p - w, p + w):
                other = grid.get(q) if 0 <= q < w * h else None
                if other and other != name:
                    beside[other] = beside.get(other, 0) + 1
        if beside:
            to = max(beside, key=beside.get)
            for p in region:
                grid[p] = to
    return grid


def portrait_labels(f, subject, which):
    icon = f["icons"][which]
    w = icon[0]
    out = portrait_thin(icon, portrait_smooth(icon, portrait_guess(f, which), rounds=2, reach=1))
    for key in (subject, (subject, which)):
        for was, name, box, like in PORTRAIT_OVERRIDES.get(key, []):
            for y in range(max(0, box[1]), min(icon[1], box[3] + 1)):
                for x in range(max(0, box[0]), min(w, box[2] + 1)):
                    p = y * w + x
                    if not solid(icon, p) or (was != "*" and out.get(p, "") != was):
                        continue
                    if like and not any(unlike(colour(icon, p), rgb(c), 0.3) < near for c, near in like):
                        continue
                    if name:
                        out[p] = name
                    else:
                        out.pop(p, None)
    return out


def runs(row):
    """A row of letters as runs: 12A3B."""
    out, i = "", 0
    while i < len(row):
        j = i
        while j < len(row) and row[j] == row[i]:
            j += 1
        out += "%d%s" % (j - i, row[i])
        i = j
    return out


def portrait_job(job):
    return portrait_labels(job[3], job[0], job[1])


def portraits(disc):
    """The portraits' labels, written to portrait_labels.inc. Returns what the page shows."""
    fighters = read(disc, "portrait")
    rows_out = ["// Made by tools/cosmetics/icon_labels.py from its table and the vanilla costumes. Do not edit.",
                "// {fighter, costume (-1: every costume, their portraits are the same picture), letters, the portrait's rows as runs",
                "// (12A3B: twelve of A, three of B): a letter, '.' for what no skin changes, ' ' for a clear pixel}"]
    shown = []
    jobs = []
    for subject in sorted(fighters):
        f = fighters[subject]
        if subject == 19 or not f["tones"] or not f["icons"] or f["icons"][0][0] != 136 or f["icons"][0][1] != 188:
            continue                                     # Sheik's is made from her model (sheik_portrait.h)
        one = all(same_shape(f["icons"][0], f["icons"][k]) for k in f["icons"])
        jobs += [(subject, which, one, f) for which in ([0] if one else sorted(f["icons"]))]
    with ProcessPoolExecutor(max(1, (os.cpu_count() or 4) - 2)) as pool:   # some seconds each
        grids = list(pool.map(portrait_job, jobs))
    for (subject, which, one, f), grid in zip(jobs, grids):
        if True:
            icon = f["icons"][which]
            w, h = icon[0], icon[1]
            names = sorted(set(grid.values()), key=lambda n: -sum(1 for v in grid.values() if v == n))
            letter = {n: LETTERS[i] for i, n in enumerate(names)}
            rows = ["".join(" " if not solid(icon, y * w + x) else letter.get(grid.get(y * w + x), ".") for x in range(w)) for y in range(h)]
            legend = ";".join("%s=%s" % (letter[n], n) for n in names)
            rows_out.append('{%d, %d, "%s", {%s}},' % (subject, -1 if one else which, legend, ", ".join('"%s"' % runs(r) for r in rows)))
            shown.append({"fighter": FIGHTERS[subject], "subject": subject, "costume": -1 if one else which, "legend": {letter[n]: n for n in names}, "rows": rows,
                          "icons": {which: icon[2].hex()}, "apart": [], "width": w, "height": h, "portrait": True})
    with open(OUT_PORTRAITS, "w", newline="\n") as o:
        o.write("\n".join(rows_out) + "\n")
    print("%d portraits labelled; %s" % (len(shown), os.path.relpath(OUT_PORTRAITS)))
    return shown


def render(disc, dol, page, shown):
    """The check's pictures, a folder a fighter: check/<fighter>/{model,icon}_{was,new}.png."""
    sys.path.insert(0, HERE)
    import coverage
    exe = coverage.build("tests/cosmetics/coverage/icon_render.cpp", coverage.STUDIO)
    subjects = sorted(set(e["subject"] for e in shown))
    folders = {s: os.path.join(page, "check", str(s)) for s in subjects}
    for s in subjects:
        os.makedirs(folders[s], exist_ok=True)
    for start in range(0, len(subjects), 6):               # six side by side
        running = [(s, subprocess.Popen([exe, disc, dol, folders[s], str(s)], stdout=subprocess.PIPE, text=True)) for s in subjects[start:start + 6]]
        for s, p in running:
            said = p.communicate()[0]
            if p.returncode:
                print("%s: the check could not draw it" % FIGHTERS[s])
                continue
            for name in ("model_was", "model_new", "icon_was", "icon_new", "portrait_was", "portrait_new"):
                if os.path.exists(os.path.join(folders[s], name + ".ppm")):
                    coverage.png(os.path.join(folders[s], name + ".ppm"), os.path.join(folders[s], name + ".png"))
                    os.remove(os.path.join(folders[s], name + ".ppm"))
            for e in shown:
                if e["subject"] == s and e["costume"] in (-1, 0):
                    e["check"] = "check/%d/" % s
                    e["said"] = said


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    fighters = read(sys.argv[1])
    page = sys.argv[2] if len(sys.argv) > 2 else None
    rows_out = ["// Made by tools/cosmetics/icon_labels.py from its table and the vanilla costumes. Do not edit.",
                "// {fighter, costume (-1: every costume, their icons are drawn alike), letters, the icon's rows: a letter, '.' for",
                "// what no skin changes, ' ' for a clear pixel}"]
    shown = []
    differing = 0
    for subject in sorted(fighters):
        f = fighters[subject]
        if not f["tones"] or not f["icons"] or f["icons"][0][0] != 24 or f["icons"][0][1] != 24:
            continue
        one = all(same_shape(f["icons"][0], f["icons"][k]) for k in f["icons"])
        for which in ([0] if one else sorted(f["icons"])):
            icon = f["icons"][which]
            if icon[0] != 24 or icon[1] != 24:
                continue
            grid = labels(f, subject, which)
            names = sorted(set(grid.values()), key=lambda n: -sum(1 for v in grid.values() if v == n))
            letter = {n: LETTERS[i] for i, n in enumerate(names)}
            rows = ["".join(" " if not solid(icon, y * 24 + x) else letter.get(grid.get(y * 24 + x), ".") for x in range(24)) for y in range(24)]
            legend = ";".join("%s=%s" % (letter[n], n) for n in names)
            rows_out.append('{%d, %d, "%s", {%s}},' % (subject, -1 if one else which, legend, ", ".join('"%s"' % r for r in rows)))
            apart = check(f, which, grid)
            differing += len(apart)
            for name, k, what in apart:
                print("%s, costume %d: %s%s: %s" % (FIGHTERS[subject], which, name, "" if k is None else " in costume %d" % k, what))
            shown.append({"fighter": FIGHTERS[subject], "subject": subject, "costume": -1 if one else which, "legend": {letter[n]: n for n in names}, "rows": rows,
                          "icons": {k: f["icons"][k][2].hex() for k in sorted(f["icons"]) if one or k == which}, "apart": [[n, k, t] for n, k, t in apart]})
    with open(OUT, "w", newline="\n") as o:
        o.write("\n".join(rows_out) + "\n")
    print("%d icons labelled; %d places where a vanilla icon isn't its model's colour; %s" % (len(shown), differing, os.path.relpath(OUT)))
    shown += portraits(sys.argv[1])
    if page:
        os.makedirs(page, exist_ok=True)
        if len(sys.argv) > 3:
            render(sys.argv[1], sys.argv[3], page, shown)
        html = open(os.path.join(HERE, "icon_labels.html"), encoding="utf-8").read().replace("/*DATA*/", json.dumps(shown))
        with open(os.path.join(page, "index.html"), "w", encoding="utf-8") as o:
            o.write(html)
        print("open " + os.path.join(page, "index.html"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
