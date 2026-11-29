CAW bridge examples - six short pieces (about 20-25 s each), each one a different way
engines and tracks talk to each other. Keep 04_ringclock.pd next to the .caw files.

01 breath          Csound -> Csound      a slow LFO track sends "breath" (caws); a pad's filter
                                         and bells' brightness follow it (cawr). Uses x-fields runs.
02 metal rain      SC -> Csound audio    SuperCollider makes a metallic texture into the bus
                                         "metal" (~cawbsend); Csound reads it (cawbrecv) and adds
                                         a wobbling tape delay and reverb. Plus a drone.
03 one melody      controller -> Csound  a controller track's notes play a Csound electric piano
   two engines     controller -> SC      (midiin) and a SuperCollider sub bass (~cawnoteon).
04 ring clock      PD <-> Csound         a PD clock sends "step"; Csound plays kick / hat on it,
                                         sends "glow" back to PD's tone, and the kick goes to PD
                                         as AUDIO (bus "kick") to ring-modulate it.
05 conductor       SC -> SC, SC -> Csd   one SC track picks a root + density every 2 s ("CAWS");
                                         a second SC track's swarm and a Csound pluck bass follow.
06 sweeps and      controller -> Csound  a CC 74 lane sweeps a filter (ctrl7); key events
   letters                               ("c" "a" "w") ring chimes through sensekey.

Engines needed (Settings > Engines): 01 Csound - 02 Csound + SuperCollider - 03 Csound + SC -
04 Csound + Pure Data - 05 Csound + SC - 06 Csound. Press DSP, then Play.
Score > Map score shows each project's patch sheet.
