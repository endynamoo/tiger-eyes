// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// One key and the Sparrow is there. Whether it may come, the game decides, as when the Ghost calls it (native/src/d1sparrow.c).
'use strict';

const TEXT = {
    none: 'You have no Sparrow equipped.',
    wait: "Your Sparrow isn't ready yet.",
    place: "You can't call a Sparrow here.",
    room: 'There is no room for a Sparrow here.',
    'not now': "Your Sparrow can't come right now.",
};

let asked = false, note = null; // { text, until }

const playing = () => mod.game.where === 'world' && !mod.game.inMenu;

mod.on('key', ev => {
    if (ev.key !== mod.settings.call || !playing()) return;
    if (ev.down && !ev.repeat && mod.player.sparrow()) {
        asked = true;
        note = null;
    }
    return true; // the game doesn't get this key
});

mod.on('draw', () => {
    if (asked && mod.player.sparrowState() !== 'coming') {
        asked = false;
        const text = TEXT[mod.player.sparrowState()]; // nothing to say when it is here, or was already
        note = text ? { text, until: mod.now() + 2.5 } : null;
    }
    if (!note || !playing()) return;
    if (mod.now() > note.until) { note = null; return; }
    const { w, h, scale } = mod.draw.size(), size = 24 * scale;
    const x = (w - mod.draw.width(size, note.text)) / 2, y = h * 0.7;
    mod.draw.text(x + 2 * scale, y + 2 * scale, size, 0x000000b0, note.text);
    mod.draw.text(x, y, size, 0xffffffff, note.text);
});
