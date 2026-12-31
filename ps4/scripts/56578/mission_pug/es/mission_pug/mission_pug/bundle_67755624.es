# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_pug\mission_pug\bundle_67755624.es
#
# The voice lines: the bundle 0x67755624, served in every slice set (no name found for it). There
# is no recording of this mission. Known: the rows, their numbers and lengths, what each line says
# (the content's own subtitles), and the order and occasions in two published transcripts of the
# original (destinypedia and Ishtar Collective, King of the Mountain). Inferred from these: the
# moment each line is given here. Ours: the second between two lines, and that a line whose moment
# has gone by is left out. In the last fight both transcripts have only some of the calls; which
# of our four waves each goes with is ours, in the order of their numbers. Line _040_25 has a
# trigger of its number out on the mountain, but both transcripts have it in the tram: they are
# followed. Nothing in the mission waits on a line. Not written: seq_pug_030_10, _030_20, _040_10,
# _060_15, _060_30 and _060_40 (no speech in the content), _050_40 (no sound), _040_20, _040_40
# and _040_50 (several remarks without a length of their own: whether they end by themselves is
# not known), _040_31, _040_32, _040_33 and _040_36 (which side a ship comes from, where the
# snipers are: in neither transcript, and nothing says when), _070_25, _070_30, _070_60, _070_70
# and _070_75 (in neither transcript: nothing says when).

@activity_bundle(0x67755624)
sequence seq_pug_020_10
sequence seq_pug_040_15
sequence seq_pug_040_25
sequence seq_pug_040_30
sequence seq_pug_040_34
sequence seq_pug_040_35
sequence seq_pug_050_10
sequence seq_pug_050_30
sequence seq_pug_060_10
sequence seq_pug_060_20
sequence seq_pug_060_50
sequence seq_pug_070_10
sequence seq_pug_070_20
sequence seq_pug_070_35
sequence seq_pug_070_40
sequence seq_pug_070_50
int moment = 0

# How far the mission is. It never goes back.
#   1  the party has landed
#   2  the tram is started
#   3  it is under way
#   4  the ship attacks it
#   5  out on the mountain
#   6  on the ledges (pt_climb_050_30)
#   7  the top is clear: what is up there?
#   8  Sepiks (pt_top_060_20)
#   9  he is off to the arena
#  10  the party is there too (pt_top_070_10)
#  11  the first wave of his Fallen
#  12  the second
#  13  the third
#  14  the fourth
#  15  he is dead
def reach(n):
    if n > moment:
        moment = n

# Waits for the moment `first`, says the line and waits for its end. Once the mission is past `last` the line is left out.
def say(line, first, last):
    sleep_until(moment >= first)
    if moment <= last:
        line.cue_start()
        sleep_until_timeout(line.is_done(), 40)  # longer than any line
        sleep(1)

@startup()
script sc_voice():
    say(seq_pug_020_10, 1, 1)
    say(seq_pug_040_15, 2, 3)
    say(seq_pug_040_25, 3, 4)
    say(seq_pug_040_30, 4, 4)
    say(seq_pug_040_34, 4, 4)
    say(seq_pug_040_35, 4, 4)
    say(seq_pug_050_10, 5, 5)
    say(seq_pug_050_30, 6, 6)
    say(seq_pug_060_10, 7, 7)
    say(seq_pug_060_20, 8, 8)
    say(seq_pug_060_50, 9, 9)
    say(seq_pug_070_10, 10, 10)
    say(seq_pug_070_20, 11, 11)
    say(seq_pug_070_35, 12, 12)
    say(seq_pug_070_40, 13, 13)
    say(seq_pug_070_50, 14, 14)
