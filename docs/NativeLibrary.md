# Native effect library

The shipped collection includes the built-in Stereo Ribbon and the 27 external presets below. Their IDs and parameter numbers are preserved. Additional scripts appear in the runtime catalog. [Script format and examples](../VizEffects/Creating%20effects.md)

| ID | Effect | Composition |
| --- | --- | --- |
| 1 | Stereo Ribbon | A double helix of woven stereo ribbons winds past all four edges. Bass plucks propagate across successive turns. |
| 1117 | Liquid Chrome | Polished liquid buckles into ribbons of reflected ultramarine, amber and ivory. A travelling stereo wave deposits fresh color into the moving surface. |
| 1118 | Endless Brocade | A peacock-feather brocade passes through two optical vanishing points in an endless spiral of jade, lapis and brass. |
| 1119 | Basalt Choir | An oblique tracking shot passes over interlocking ceramic organ stops. The raised columns occlude one another and reveal recessed windows. |
| 1033 | Mycelium Dream | Three luminous caps rise above an interwoven mycelial network carrying pulses between the stems. |
| 1034 | Solar Furnace | Rolling cells of flame merge above a full-width convecting plasma bed and throw sparks into a red corona. |
| 1005 | Aurora Cathedral | Three overhead auroral curtains converge in perspective above a sharp sine-wave horizon and a rippling inlet. |
| 1037 | Lotus of Light | A tessellated pond of staggered lacquer lotuses opens at different angles, with gold pollen and jade water. |
| 1013 | Phasegate Tunnel | A flight through nested glass bells, each tuned to a different region of the spectrum. |
| 1032 | Datamosh Garden | A botanical relief print in jade and copper with displaced impressions of wet ink. |
| 1057 | Satin Cyclone | An asymmetric bolt of garnet satin spirals into a dark eye, with a stitched gold hem and an indigo reverse. |
| 1063 | Event Horizon Choir | A black lens bends a cloudy stellar sky through an accretion disk with opposing helical jets. |
| 1113 | Op Art Oasis | Three rolling optical lenses distort a black-and-ivory print with displaced spot inks. |
| 1114 | Atlas Afterimage | A live silk moth spreads its engraved wings across a faceted cabinet of rotating optical afterimages. |
| 1115 | Mercury Orchard | Pools of polished liquid metal neck together and separate inside a cobalt and tangerine light box. |
| 1116 | Voltage Arcade | A banking flight through an angular vault of suspended signal rails, luminous portals and clusters of racing lights. |
| 1120 | Abyssal Ballet | Three translucent jellyfish pulse beneath shafts of light. Bass sends luminous waves down the tentacles. |
| 1121 | Vermilion Tide | Indigo woodcut waves break under a red sun. Stereo samples trace the foam and low notes swell the sun. |
| 1122 | Nova Cascade | A spinning firework scatters glowing comets. Each bass strike launches an expanding ring through the trails. |
| 1123 | Sainte Chapelle | A rose window of colored glass opens to the bass. Individual bands light the panes and cymbals catch the gold. |
| 1124 | Midnight Express | A night drive between neon towers. Drum hits race along the wet road and vocals light up the skyline. |
| 1125 | Koi Nocturne | Two patterned carp circle a moonlit pool. Kicks sweep their tails and high notes glint on their scales. |
| 1126 | Opal Fault | Rippling bands of polished agate open to reveal sparkling crystals. Bass splits the seam and treble lights the facets. |
| 1127 | Sidereal Clock | An astronomical watch exposes turning brass gears. Kicks wind the train and mids sweep light around the dial. |
| 1128 | Arc Reactor | Stereo waveforms arc between paired electrodes, branching on high notes and leaving violet trails. |
| 1129 | Cut Paper Sky | Layers of cut paper part to reveal a moonlit forest. Frequency bands reshape the opening and treble lights the stars. |
| 1130 | Infinity Glass | An iridescent glass trefoil turns through itself. Low notes inflate the tube and the midrange twists the internal reflections. |
| 1131 | Phosphor Sea | Rows of phosphorescent beads roll toward the viewer. The spectrum lifts columns and the waveform rides the crest. |

The filter remembers the last accepted effect ID in the Windows user profile. New graphs start on that scene. A missing or retired ID resolves to Stereo Ribbon. Hosts can read the initial selection from `GetEffectStatus` and enumerate the current catalog with `GetEffect`. See the [host contract](EffectControl.md).

The render worker prepares the destination while the outgoing scene continues to animate. On the first ready frame it draws the new effect directly to the output. The default output cap is 1440p, with explicit 4K support. CPU recovery uses Stereo Ribbon.
