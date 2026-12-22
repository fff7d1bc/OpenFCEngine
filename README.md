# OpenFCEngine

OpenFCEngine is an open-source reimplementation of the *Future Cop: L.A.P.D.*
engine. The goal is a faithful reconstruction that follows the original
1998 Windows release tick for tick, so your muscle memory still works and
even speedrunners won't feel any difference. It keeps the original game's
structural, load-bearing bugs intact while addressing some of the
shortcomings and bugs that don't affect gameplay.

The project began with reverse engineering using
[PCRecomp](https://github.com/sp00nznet/pcrecomp), which translated the
original executable's x86 code into C and provided a playable reference.
Recorded playthroughs and automated tests helped preserve the game's timing,
controls and behavior as the engine was rebuilt in stages.

The translated game routines were replaced with native C implementations
before the [first public commit](https://github.com/fff7d1bc/OpenFCEngine/commit/dc76b78db3188cd59265b046216cad52c0224e01).
OpenFCEngine still uses [modified parts of the PCRecomp runtime](vendor/pcrecomp/).

The original game files aren't included. You'll need **your own copy of
the English Windows release** to play.
