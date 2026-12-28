# Tiger Eyes: Destiny 1 in VR, with people to play with

**First look, December 27, 2026** · A fork of **[Project Tiger](https://github.com/p3n1cillin/project-tiger-source)** · No download yet

**The original Destiny on your own PC: from the inside, with a VR headset and your own hands, and with a Tower that isn't empty.** Tiger Eyes adds two
things to Project Tiger's work: full VR in true stereo 3D, where you aim, holster and reload with your hands, and AI players with names, armor, moods and a
memory of you.

**[🐯 Project Tiger, which all of this stands on](https://github.com/p3n1cillin/project-tiger-source)** · **[Their website and Dev Blogs](https://d1reimagined.com)** ·
**[Tell us something](https://github.com/endynamoo/project-tiger-source/issues)**

- **Can you play Destiny 1 in VR?** We do, on patrol in the Cosmodrome, since December 27, 2026. It is a first look: expect jank.
- **Which headsets?** It runs through OpenXR. We play it on a Quest 3 over Virtual Desktop; no other headset has been tried yet.
- **Is there a download?** Not yet. Today you build it from source. The launcher is being made.
- **What do I need?** Your own copy of the PS4 game, in its final version (build 56578). No game files are in here, and we don't help to get them.
- **Are the other players real?** No. They are AI players on your own PC, and they never go to anybody else's servers.

## 🐯 A fork of Project Tiger

**[Project Tiger](https://github.com/p3n1cillin/project-tiger-source)** brings Destiny 1 back: it rebuilds the game's online services, and runs the final PS4 version on PC, natively and
through the shadPS4 emulator. The servers, the native runner, the missions: that is their work and the work of the people they build on. If you like what you see here,
**star their repository first**.

Tiger Eyes is where VR and the AI players grow. What is good for the game on a normal screen goes back to them as pull requests, one feature at a time. They have not checked what is here: when something
breaks in Tiger Eyes, tell us, not them.

## Seen in the headset

One eye's view, recorded on the PC. *First evening, December 27, 2026, patrol in the Cosmodrome.*

**Your own body.** Look down, and there are your Guardian's chest, arms and hands. Reach over your shoulder for the sniper rifle, and take it with both hands.

<p align="center">
  <img src="https://raw.githubusercontent.com/endynamoo/project-tiger-source/media/vr-body.webp" width="640" alt="From a Guardian's own eyes in the Cosmodrome: the left hand is held up, the right one puts a red hand cannon over the shoulder and comes back with a sniper rifle, and the left hand takes hold of it">
</p>

**Out of rounds? Load it yourself.** The empty gun clicks and waits. Take a magazine from your hip and bring it to the gun.

<p align="center">
  <img src="https://raw.githubusercontent.com/endynamoo/project-tiger-source/media/vr-reload.webp" width="640" alt="The hand cannon fires until it is empty, the left hand goes down to the hip and comes back to the gun, and the empty drum drops out">
</p>

**True stereo.** Both eyes' pictures are made in the same frame, 2688 by 2880 for each eye, and the gun points where your hand points, wherever you look.

<p align="center">
  <img src="https://raw.githubusercontent.com/endynamoo/project-tiger-source/media/vr-stereo.webp" width="720" alt="The left and the right eye's pictures side by side: two hands with a hand cannon, the Cosmodrome behind them">
</p>

## Seen in the game: people to play with

**Nobody looks like anybody else.** AI players run about in the Tower, stop at the vendors and look at who goes by. Each has a name, a class, armor and a shader of their own.

<p align="center">
  <img src="https://raw.githubusercontent.com/endynamoo/project-tiger-source/media/ai-players.webp" width="640" alt="The Tower's plaza at night: AI players in white, black and red armor run past, each with a name over their head">
</p>

**Strangers on patrol.** They come in groups of one to three and have plans of their own.

<p align="center">
  <img src="https://raw.githubusercontent.com/endynamoo/project-tiger-source/media/ai-patrol.webp" width="640" alt="Patrol in the Cosmodrome: a group of AI players with names over their heads fights beside the player">
</p>

## What works

✅ seen working, in the headset or in the game. 🧪 built, and not tried there yet. 🔧 being built.

| **VR** | | **AI players** | |
|---|---|---|---|
| True stereo, both eyes in one frame | ✅ | In the Tower, up to 16 players | ✅ |
| Aim with your hand, look with your head | ✅ | On patrol, in groups of their own | ✅ |
| Holsters at the hip and over both shoulders | ✅ | In the Crucible, on the right teams | ✅ |
| Two hands on the gun | ✅ | 1,000 names, about half of them people you have met | ✅ |
| Reloading by hand | ✅ | Four kinds of people: grinders, sherpas, sweats, casuals | ✅ |
| Your Quest's buttons in the game's own prompts | ✅ | Classes, armor and shaders of their own | ✅ |
| Your own body | ✅ early | Friends in the game's own friends list: invite one | ✅ |
| Menus and films on a curved screen that follows you | ✅ early | In a strike, up to the first fight | ✅ early |
| Highlights and reflections for each eye | ✅ early | New, regular and elite players, with guns that fit the map | 🧪 |
| Snap turning | 🧪 | Joining public events, going for chests | 🧪 |
| The display on a curved panel in front of you | 🔧 | Text chat: they write, and answer | 🧪 |
| Scopes that magnify | 🔧 | A whole strike | 🧪 |

## Controls in VR

| On foot | |
|---|---|
| **Right hand** | Points the gun. The trigger fires |
| **Left hand** | Squeeze the grip at the front of the gun to hold it with both hands |
| **Aim down the sights** | Raise the gun to your eye, or hold the right stick up |
| **Holsters** | Reach there and squeeze the grip: primary at the right hip, special behind the right shoulder, heavy behind the left one |
| **Reload** | Take a magazine from your left hip and bring it to the gun, or push the empty gun down onto the hip. **X** works as well |
| **Grenade, melee, super** | Left trigger, a click of the right stick 🧪, both together 🧪 |
| **Move, turn** | Left stick, right stick |
| **A, B, X, Y** | Jump, crouch, reload or use, next weapon |
| **Ghost** | Hold the right stick's click, and press **X** |

Left-handed? There is a setting that swaps the hands. In menus and on a Sparrow the buttons are the pad's. All of it, with every setting: [native/README.md](native/README.md).

## Where it stands

One evening of VR, on one PC (Radeon RX 9070 XT, Quest 3 over Virtual Desktop): 68 to 88 stereo pictures a second on patrol.

**Known to be broken**
- **A shot's recoil can turn you.** It must only kick the gun. Being fixed.
- **A big weapon passes in front of your eyes** on its way over the shoulder. Fixed, and not yet seen in the headset.
- **Your shadow** holds the gun in another place than you do. Fixed, and not yet seen in the headset.
- **The first visit to a place** starts on the flat screen, until its shaders are built.
- **The Fallen dropship** on patrol can't be seen, and shoots all the same.

**Next:** scopes, the display in front of you, grenades and punches with your own movements, and the launcher with a download.

The game itself is not complete either. How far it is, activity by activity: [Project Tiger's progress](https://github.com/p3n1cillin/project-tiger-source#progress-to-100).

## Build it

There is no installer yet. You need Windows, your own copy of the game, and an installed [Project Tiger release](https://github.com/p3n1cillin/project-tiger-source/releases) for its servers.

1. Set the game up as [Project Tiger's guide](docs/TESTING.md) says, and see that it runs.
2. Build the native runner: [native/README.md](native/README.md) says how, with and without VR.
3. The AI players: [lab/crucible-bots/README.md](lab/crucible-bots/README.md).
4. The launcher, to look at: [launcher/README.md](launcher/README.md).

What this project is, how it follows Project Tiger and what a release will hold: [docs/TIGER-EYES.md](docs/TIGER-EYES.md).

## Credits

**Tiger Eyes is a small part on top of a great deal of other people's work.**

- **[Project Tiger](https://github.com/p3n1cillin/project-tiger-source)**, led by **p3n1cillin**, and [everyone who builds it](https://github.com/p3n1cillin/project-tiger-source/graphs/contributors): the services, the native runner,
  the missions, the tools. And the first Crucible bots, which our AI players grew from.
- **[aknumbers](https://gitlab.com/aknumbers/d1preservation)**, the Destiny 1 Preservation Project: most of the PS4 work below all of this.
- **[shadPS4](https://github.com/shadps4-emu/shadPS4)** and its contributors: the emulator.
- **The people who took the Tiger engine apart**, among them [MontagueM](https://github.com/MontagueM) (Charm), [v4nguard](https://github.com/v4nguard), [cohaereo](https://github.com/cohaereo) and
  [Blam Network](https://github.com/Blam-Network).
- **Everybody else**, by name, with what of theirs is used: **[CREDITS.md](CREDITS.md)**.

**The VR part** builds on our own mods **[Coral Eyes](https://github.com/endynamoo/rubiconvr)** for Armored Core VI and **[Genkō](https://github.com/endynamoo/tsushimavr)** (MIT): the holsters, the reload, the curved screen that follows you
and the buttons' pictures began there. It speaks to the headset through Khronos' **[OpenXR](https://www.khronos.org/openxr/)**.

**AI assistance:** much of the code and these pages was written with AI assistants, and tried in the game and in the headset by a person.

## Rights

Unofficial. Destiny is Bungie's, PlayStation is Sony's; neither has made this, supports it or has anything to do with it. The clips show the game being played. Nothing in here contains the game, its keys or its files.

The code is GPL-2.0-or-later unless a file says otherwise, as Project Tiger's PS4 part is: [LICENSE](LICENSE), [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
