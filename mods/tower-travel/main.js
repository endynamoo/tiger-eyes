// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// In the Tower: a list of destinations. The game goes to the one picked by itself, without stopping in orbit.
'use strict';

const TEXT = {
    title: 'Where to?',
    keys: 'Arrows: choose   Enter: go   Esc: close',
    hint: ': pick a destination',
    going: 'On the way: ',
    shut: "You can't go there yet.",
    stuck: 'The game stayed here. Try again, or go by way of orbit.',
};
// Activity indexes of 56578, with the names of tools/launcher/activities.tsv and ps4/fixtures/56578/worlds/activities.tsv
// (tests/test_tower_travel.py). The Crucible is left out: a Private Match needs its lobby, which is a page of orbit.
const PLACES = [
    ['Patrol', [
        [93, 'Patrol the Cosmodrome'], [96, 'Patrol the Moon'], [97, 'Patrol Venus'], [95, 'Patrol Mars'],
        [94, 'Patrol the Dreadnaught'], [424, 'Patrol the Plaguelands'],
    ]],
    ['Story', [
        [164, 'A Guardian Rises'], [166, 'Restoration'], [168, 'The Dark Within'], [170, 'The Warmind'],
        [172, 'The Last Array'], [174, 'The Dark Beyond'], [176, "The World's Grave"], [178, 'The Sword of Crota'],
        [180, 'Chamber of Night'], [182, 'Shrine of Oryx'], [184, "A Stranger's Call"], [187, 'Ishtar Collective'],
        [189, 'The Archive'], [191, 'Scourge of Winter'], [193, 'Eye of a Gate Lord'], [196, 'Exclusion Zone'],
        [198, 'The Buried City'], [200, "The Garden's Spire"], [202, 'A Rising Tide'], [204, 'The Black Garden'],
        [207, 'Fist of Crota'], [209, 'Siege of the Warmind'], [211, 'The Wakening'], [214, 'A Kell Rising'],
        [216, 'The Ruling House'], [218, "Queen's Ransom"], [220, 'The Silent Fang'], [223, "Wolves' Gambit"],
        [225, 'Tenebrous Tunnels'], [235, 'The Coming War'], [238, 'Lost to Light'], [240, "Summoner's Circle"],
        [241, "Cayde's Stash"], [244, "The Prime's Path"], [246, 'Knock Knock'], [250, "Fear's Embrace"],
        [254, 'Enemy of My Enemy'], [256, 'A New Den'], [259, 'Paradox'], [261, 'Blighted Coven'],
        [268, 'Last Rites'], [270, 'Outbound Signal'], [273, 'Regicide'], [275, 'The Dreadnaught'],
        [277, 'The Promethean Code'], [387, 'King of the Mountain'], [389, 'The Walls Come Down'],
        [391, 'The Plaguelands'], [393, 'Download Complete'], [395, 'The Iron Tomb'], [457, 'Bad Blood'],
    ]],
    ['Strikes', [
        [79, 'The Will of Crota (first version)'], [80, 'Dust Palace'], [81, 'Cerberus Vae III'],
        [86, "Winter's Run"], [288, 'Fallen S.A.B.E.R.'], [291, 'The Sunless Cell'], [294, 'Shield Brothers'],
        [297, 'Echo Chamber'], [555, 'The Shadow Thief'], [561, 'The Will of Crota (later version)'],
    ]],
    ['Raids', [
        [12, 'Vault of Glass'], [15, "Crota's End"], [160, "King's Fall"],
    ]],
];
const ROWS = 14, HINT = 8, PATIENCE = 6;
const COLOUR = { open: 0xffffffff, shut: 0x8c8c8cff, title: 0xffe066ff, dim: 0xb4b4b4ff, refused: 0xff5c5cff };

let open = false, tab = 0, was = false;
const row = PLACES.map(() => 0);
let note = null; // { text, colour, until }
let going = null; // { name, until }

const here = () => mod.game.where === 'world' && mod.travel.here();
const say = (text, colour, seconds) => { note = { text, colour, until: mod.now() + seconds }; };

function close() {
    if (!open) return;
    open = false;
    mod.input.capture(false);
}

function move(by) {
    const last = PLACES[tab][1].length - 1;
    row[tab] = Math.max(0, Math.min(last, row[tab] + by));
}

function go() {
    const [activity, name] = PLACES[tab][1][row[tab]];
    if (mod.travel.may(activity) === false) {
        say(TEXT.shut, COLOUR.refused, 3);
        return;
    }
    close();
    if (mod.travel.go(activity)) going = { name, until: mod.now() + PATIENCE };
    else say(TEXT.stuck, COLOUR.refused, HINT);
}

mod.on('key', ev => {
    if (!open) {
        if (!ev.down || ev.repeat || ev.key !== mod.settings.open || ev.alt || ev.ctrl || mod.game.inMenu || going || !here()) return false;
        open = mod.input.capture(true);
        if (open) note = null;
        return open;
    }
    if (!ev.down) return false;
    switch (ev.key) {
    case 'up': move(-1); break;
    case 'down': move(1); break;
    case 'page_up': move(-ROWS); break;
    case 'page_down': move(ROWS); break;
    case 'home': move(-1000); break;
    case 'end': move(1000); break;
    case 'left': tab = (tab + PLACES.length - 1) % PLACES.length; break;
    case 'right':
    case 'tab': tab = (tab + 1) % PLACES.length; break;
    case 'enter':
    case 'numpad_enter': if (!ev.repeat) go(); break;
    case 'escape': close(); break;
    case mod.settings.open: if (!ev.repeat) close(); break;
    }
    return true;
});

mod.on('wheel', dy => {
    if (!open) return false;
    move(dy > 0 ? -1 : 1);
    return true;
});

mod.on('game', () => {
    if (mod.game.where !== 'world') {
        going = null;
        note = null;
        was = false;
    }
    if (mod.game.where !== 'world' || mod.game.inMenu) close();
});

function line(text, colour, w, h, size) {
    const x = (w - mod.draw.width(size, text)) / 2, y = h * 0.8;
    mod.draw.text(x + 1, y + 1, size, 0x000000cc, text);
    mod.draw.text(x, y, size, colour, text);
}

mod.on('draw', () => {
    if (mod.game.where !== 'world') return;
    const { w, h, scale } = mod.draw.size(), size = 18 * scale, now = mod.now();
    const can = here();
    if (can && !was && mod.settings.hint) say(mod.keyName('open') + TEXT.hint, COLOUR.title, HINT);
    was = can;
    if (going && now >= going.until) {
        going = null;
        say(TEXT.stuck, COLOUR.refused, HINT);
    }
    if (going) line(TEXT.going + going.name, COLOUR.title, w, h, size);
    else if (note && now < note.until && !mod.game.inMenu) line(note.text, note.colour, w, h, size);
    if (!can) close();
    if (!open) return;

    const step = size * 1.45, pad = size, width = size * 26, height = step * (ROWS + 4) + pad * 2;
    const x = (w - width) / 2, top = Math.max(0, (h * 0.78 - height) / 2);
    mod.draw.rect(x, top, width, height, 0x0a0e14e0, pad / 2);
    let y = top + pad;
    mod.draw.text(x + pad, y, size * 1.2, COLOUR.title, TEXT.title);
    y += step * 1.4;
    let at = x + pad;
    PLACES.forEach(([name], i) => {
        const wide = mod.draw.width(size, name);
        mod.draw.text(at, y, size, i === tab ? COLOUR.open : COLOUR.shut, name);
        if (i === tab) mod.draw.rect(at, y + size * 1.25, wide, Math.max(1, 2 * scale), COLOUR.title);
        at += wide + size * 1.6;
    });
    y += step * 1.4;
    const list = PLACES[tab][1], first = Math.max(0, Math.min(list.length - ROWS, row[tab] - (ROWS >> 1)));
    list.slice(first, first + ROWS).forEach(([activity, name], i) => {
        const may = mod.travel.may(activity);
        if (first + i === row[tab]) mod.draw.rect(x + pad / 2, y - size * 0.15, width - pad, step, 0xffffff28, pad / 4);
        mod.draw.text(x + pad, y, size, may ? COLOUR.open : COLOUR.shut, name);
        y += step;
    });
    mod.draw.text(x + pad, top + height - pad - size, size * 0.85, COLOUR.dim, TEXT.keys);
});
