# AI assistance

Recharged is built with AI assistance. We want to be clear about how, and where
we stand.

We see AI as a power tool. Like a chainsaw, it is dangerous in careless hands
and a huge multiplier in trained ones. This is a passion project, and AI does
not change that: it lets a small team take on a project of this size and spend
its care where it matters, on bringing Mario Strikers Charged to PC.

What AI cannot change is the game itself. Its code comes from
[mscharged-decomp](https://github.com/yannicksuter/mscharged-decomp),
reconstructed until it compiles to the exact bytes of the retail Wii
executable. Rules, physics and timing are the original's: verified, not
invented.

How we use it:

- **Code.** What Recharged adds around the game (graphics, sound,
  controllers, the launcher and online play) is mostly crafted by hand. AI
  coding agents assist along the way, for example with refactoring, tests and
  repetitive changes. They speed up the work; they don't make the decisions.
  Design and architecture are ours, every change is reviewed, and nothing ships
  until it builds and passes its tests on every platform and has been tried in
  the game.
- **Debugging and analysis.** AI helps us read crash reports and logs faster
  and analyse huge time series in depth, such as our performance and frame-time
  recordings.
- **Documentation.** English is not our first language. Much of the
  documentation is corrected or rewritten with LLMs, from our notes and the code.

**Assets are temporary.** To prototype interfaces, we recycle existing
graphics, and we also allow ourselves to create temporary assets with AI-based
tools. These are placeholders: the prototyping will be followed by a design
process that does not involve AI. Designers who want to be part of that are
very welcome:
[open an issue](https://github.com/previouslevelgames/recharged/issues).

The responsibility stays with us. Every bug in Recharged is ours, not the
tool's. And there will be bugs.

We know AI is a contested topic. If you would rather not use software built
this way, we respect that. If you enjoy playing again, or want to contribute,
you are very welcome.
