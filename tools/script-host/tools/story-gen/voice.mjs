// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The voice lines of a mission nobody recorded, as one encounter file: the dialogue bundle itself. The mission says how far it is
// (reach), and one thread says the lines in their order, so no line starts over another and each is said once.
//
//   moments: [[number, what it is], ...]  the steps of the mission a line can wait for
//   lines:   [[row, first, last], ...]    said once the mission is at moment `first`, left out when it is already past `last`
//   quiet:   true for a mission with something to be heard between two lines: quiet() says that none is being said or due
//   trigs:   the bundle's own triggers. The phase they lie in arms them and waits on them, so none counts before its time
//   left:    the rows that are not written, and why

const SPEAKS = (title) =>
  `Known: the rows, their numbers and lengths, what each line says (the content's own subtitles), and the order and occasions in two published transcripts of the original (destinypedia and Ishtar Collective, ${title}). Inferred from these: the moment each line is given here. Ours: the second between two lines, and that a line whose moment has gone by is left out.`;

export const voice = ({ bundle, id, title, note, left, moments, lines, trigs = [], quiet = false }) => ({
  bundle,
  id,
  plain: true,
  header: `The voice lines: the bundle 0x${(id >>> 0).toString(16).padStart(8, "0")}, served in every slice set (no name found for it). There is no recording of this mission. ${SPEAKS(title)}${note ? ` ${note}` : ""} Nothing in the mission waits on a line. Not written: ${left}.`,
  extraDecls: ["int moment = 0", ...(quiet ? ["bool speaking = false"] : [])],
  body(e) {
    for (const [row] of lines) e.decl("sequence", row);
    e.trig(...trigs);
    const width = Math.max(...lines.map(([row, a, b]) => `${row}, ${a}, ${b}`.length));
    return `# How far the mission is. It never goes back.
${moments.map(([n, what]) => `#  ${String(n).padStart(2)}  ${what}`).join("\n")}
def reach(n):
    if n > moment:
        moment = n

# Waits for the moment \`first\`, says the line and waits for its end. Once the mission is past \`last\` the line is left out.
def say(line, first, last):
${quiet ? "    speaking = moment >= first\n" : ""}    sleep_until(moment >= first)
${quiet ? "    speaking = true\n" : ""}    if moment <= last:
        line.cue_start()
        sleep_until_timeout(line.is_done(), 40)  # longer than any line
        sleep(1)
${quiet ? "\ndef quiet():\n    return not speaking\n" : ""}
@startup()
script sc_voice():
${lines.map(([row, a, b, what]) => (what ? `    ${`say(${row}, ${a}, ${b})`.padEnd(width + 5)}  # ${what}` : `    say(${row}, ${a}, ${b})`)).join("\n")}`;
  },
});
