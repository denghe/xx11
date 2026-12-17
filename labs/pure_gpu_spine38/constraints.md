# Spine 3.8 constraint comparisons

Release build on Radeon RX 9070. Each row passed the component limits of 0.0005 for the basis and 0.05 for translation in skeleton units. The two maxima can occur at different times. The final columns identify the largest error relative to its limit.

All bones are included. Rows named constraint-cases and path-cases use custom rigs. Other rows use official Spine exports. The path-only suite covers Stretchyman, Vine, Tank, Mix-and-Match and path-cases. See [test procedure and scope](README.md#p3-path-constraints).

The 52 single-clip comparisons cover 1,551,591 bone matrices. The 16 path comparisons are a subset of these rows.

| Rig and animation | Times | Bones checked | Max basis | Max translation | Worst bone | Seconds |
|---|---:|---:|---:|---:|---|---:|
| spineboy-ess/death | 578 | 18/18 | 0.00000122 | 0.00025177 | gun-tip | 0.4721322 |
| spineboy-ess/hit | 518 | 18/18 | 0.00000149 | 0.00036621 | gun-tip | 0.2333100 |
| spineboy-ess/idle | 524 | 18/18 | 0.00000102 | 0.00021362 | gun-tip | 0.5175885 |
| spineboy-ess/jump | 566 | 18/18 | 0.00000122 | 0.00030518 | gun-tip | 0.6822746 |
| spineboy-ess/run | 558 | 18/18 | 0.00000122 | 0.00019836 | gun-tip | 0.3156250 |
| spineboy-ess/shoot | 526 | 18/18 | 0.00000077 | 0.00015259 | gun-tip | 0.3843750 |
| spineboy-ess/walk | 553 | 18/18 | 0.00000120 | 0.00017548 | gun-tip | 0.6046875 |
| spineboy-pro/aim | 1 | 64/64 | 0.00000072 | 0.00012207 | gun-tip | 0.0000000 |
| spineboy-pro/death | 584 | 64/64 | 0.00000139 | 0.00030518 | gun-tip | 0.2505192 |
| spineboy-pro/hoverboard | 601 | 64/64 | 0.00000186 | 0.00024414 | hair2 | 0.0468750 |
| spineboy-pro/idle | 521 | 64/64 | 0.00000137 | 0.00024414 | hair2 | 0.1757848 |
| spineboy-pro/idle-turn | 533 | 64/64 | 0.00000244 | 0.00067139 | gun-tip | 0.0000100 |
| spineboy-pro/jump | 584 | 64/64 | 0.00000118 | 0.00036621 | hair2 | 0.5494654 |
| spineboy-pro/portal | 646 | 64/64 | 0.00000393 | 0.00042725 | hair2 | 1.1667000 |
| spineboy-pro/run | 577 | 64/64 | 0.00000256 | 0.00027466 | gun-tip | 0.4999900 |
| spineboy-pro/run-to-idle | 521 | 64/64 | 0.00000152 | 0.00024414 | hair4 | 0.1828354 |
| spineboy-pro/shoot | 536 | 64/64 | 0.00000286 | 0.00012207 | muzzle-ring | 0.2300660 |
| spineboy-pro/walk | 563 | 64/64 | 0.00000200 | 0.00024414 | hair2 | 0.0203133 |
| raptor-pro/gun-grab | 533 | 74/74 | 0.00000197 | 0.00024414 | bone | 0.0000000 |
| raptor-pro/gun-holster | 527 | 74/74 | 0.00000274 | 0.00024414 | front-bracer | 0.5846646 |
| raptor-pro/jump | 614 | 74/74 | 0.00005022 | 0.00207520 | front-bracer | 0.3333100 |
| raptor-pro/roar | 659 | 74/74 | 0.00003484 | 0.00140381 | front-bracer | 0.4666900 |
| raptor-pro/walk | 608 | 74/74 | 0.00000808 | 0.00044250 | front-foot1 | 0.0667000 |
| alien-pro/death | 697 | 28/28 | 0.00000525 | 0.00048828 | eye-pupil | 1.2666900 |
| alien-pro/hit | 515 | 28/28 | 0.00000128 | 0.00016785 | eye-highlight | 0.0800701 |
| alien-pro/jump | 545 | 28/28 | 0.00000131 | 0.00012207 | lower-back-arm | 0.6081033 |
| alien-pro/run | 545 | 28/28 | 0.00000097 | 0.00009155 | upper-back-arm | 0.2828125 |
| owl-pro/blink | 513 | 20/20 | 0.00000071 | 0.00006104 | leaf-4 | 0.0000000 |
| owl-pro/down | 1 | 20/20 | 0.00000071 | 0.00006104 | leaf-4 | 0.0000000 |
| owl-pro/idle | 653 | 20/20 | 0.00000102 | 0.00018311 | leaf-5 | 3.2031410 |
| owl-pro/left | 1 | 20/20 | 0.00000071 | 0.00006104 | leaf-4 | 0.0000000 |
| owl-pro/right | 1 | 20/20 | 0.00000071 | 0.00006104 | leaf-4 | 0.0000000 |
| owl-pro/up | 1 | 20/20 | 0.00000071 | 0.00006104 | leaf-4 | 0.0000000 |
| stretchyman-pro/sneak | 619 | 55/55 | 0.00001696 | 0.00079346 | front-leg4 | 1.5011718 |
| constraint-cases/inherit-ik-transform | 518 | 33/33 | 0.00032949 | 0.01053715 | uniformChild | 0.6289062 |
| constraint-cases/reflection | 515 | 33/33 | 0.00000089 | 0.00001526 | resetChild | 0.9238281 |
| constraint-cases/timeline | 533 | 33/33 | 0.00043350 | 0.01385641 | uniformChild | 0.7402344 |
| vine-pro/grow | 539 | 18/18 | 0.00000656 | 0.00079346 | vine10 | 2.6126876 |
| tank-pro/drive | 800 | 115/115 | 0.00002320 | 0.00219727 | tread18 | 4.3306637 |
| tank-pro/shoot | 602 | 115/115 | 0.00003958 | 0.00117493 | smoke14 | 0.4667000 |
| mix-and-match-pro/aware | 596 | 143/143 | 0.00000548 | 0.00012207 | arm-back-up-3 | 0.1937560 |
| mix-and-match-pro/blink | 536 | 143/143 | 0.00000286 | 0.00012207 | arm-front-up-5 | 0.0000000 |
| mix-and-match-pro/dance | 554 | 143/143 | 0.00000656 | 0.00024414 | arm-back-up-4 | 0.0478516 |
| mix-and-match-pro/dress-up | 761 | 143/143 | 0.00000742 | 0.00021362 | arm-back-up-3 | 1.5332900 |
| mix-and-match-pro/idle | 581 | 143/143 | 0.00000638 | 0.00024414 | arm-back-up-4 | 0.1481162 |
| mix-and-match-pro/walk | 566 | 143/143 | 0.00000566 | 0.00043869 | arm-front-up-5 | 0.3971553 |
| path-cases/combined | 527 | 14/14 | 0.00001580 | 0.00009346 | p1b0 | 0.7167969 |
| path-cases/mix | 521 | 14/14 | 0.00000083 | 0.00000763 | p2b2 | 1.0000000 |
| path-cases/override | 521 | 14/14 | 0.00000069 | 0.00001144 | p0b1 | 0.3398438 |
| path-cases/position | 515 | 14/14 | 0.00005972 | 0.00100899 | p1b0 | 0.7304688 |
| path-cases/spacing | 521 | 14/14 | 0.00000364 | 0.00002289 | p1b2 | 0.3320312 |
| path-cases/switch | 538 | 14/14 | 0.00001580 | 0.00009346 | p1b0 | 0.7167969 |

## Animation state

The official AnimationState reference uses independent snapshots for each sample. The custom path comparisons below use the same matrix limits.

| Playback | Samples | Max basis | Max translation | Max vertex |
|---|---:|---:|---:|---:|
| spineboy-ess/walk > run | 144 | 0.0000012 | 0.0003052 | 0.0003357 |
| spineboy-ess/idle > walk | 144 | 0.0000011 | 0.0001984 | 0.0002289 |
| spineboy-ess/walk > run (cut) | 144 | 0.0000012 | 0.0003052 | 0.0003357 |
| spineboy-ess/walk + shoot | 130 | 0.0000012 | 0.0001831 | 0.0004272 |
| spineboy-ess/walk + shoot (50%) | 130 | 0.0000012 | 0.0001984 | 0.0004883 |
| spineboy-ess/walk > run + shoot | 144 | 0.0000012 | 0.0002136 | 0.0004272 |
| spineboy-pro/walk > run | 144 | 0.0000039 | 0.0002441 | 0.0003052 |
| spineboy-pro/walk + aim | 130 | 0.0000020 | 0.0003662 | 0.0005798 |
| spineboy-pro/walk + aim + shoot | 130 | 0.0000066 | 0.0005646 | 0.0009232 |
| raptor-pro/walk + gun-grab | 130 | 0.0000045 | 0.0003662 | 0.0004883 |
| raptor-pro/walk + gun-holster | 130 | 0.0000045 | 0.0003662 | 0.0004883 |
| tank-pro/drive + shoot | 130 | 0.0000396 | 0.0010719 | 0.0014986 |
| mix-and-match-pro/walk + blink | 130 | 0.0000053 | 0.0002594 | 0.0002594 |
| tank-pro/shoot + drive (50%) | 130 | 0.0000396 | 0.0012207 | 0.0015106 |
| spineboy-pro/aim | 130 | 0.0000017 | 0.0004272 | 0.0004730 |

| Rig and animation | Times | Bones checked | Max basis | Max translation | Worst bone | Seconds |
|---|---:|---:|---:|---:|---|---:|
| path-cases/switch + override | 604 | 14/14 | 0.00001162 | 0.00008202 | p1b0 | 3.7195311 |
| path-cases/switch > override | 604 | 14/14 | 0.00001086 | 0.00005817 | p1b0 | 1.7160156 |
| path-cases/switch + override + mix | 604 | 14/14 | 0.00004293 | 0.00008202 | p0b0 | 0.7726563 |
| path-cases/switch > override + spacing | 604 | 14/14 | 0.00001338 | 0.00005817 | p0b2 | 3.9710937 |

## New menu clips at 10,000 instances

Each clip ran at 1920 x 1080. Each of three reference times checks all instance matrices and active vertices from 64 instances. The final column counts enlarged tiles with foreground pixels. Vine uses a visible fixed phase for that column only.

| Playback | Samples | Max basis | Max translation | Max vertex | Tiles |
|---|---:|---:|---:|---:|---:|
| vine-pro/grow | 3 | 0.0000074 | 0.0008545 | 0.0007324 | 10000/10000 |
| tank-pro/drive | 3 | 0.0000502 | 0.0039673 | 0.0029297 | 10000/10000 |
| tank-pro/shoot | 3 | 0.0000505 | 0.0014648 | 0.0016174 | 10000/10000 |
| mix-and-match-pro/aware | 3 | 0.0000074 | 0.0003624 | 0.0001831 | 10000/10000 |
| mix-and-match-pro/blink | 3 | 0.0000029 | 0.0001221 | 0.0001831 | 10000/10000 |
| mix-and-match-pro/dance | 3 | 0.0000074 | 0.0009575 | 0.0002441 | 10000/10000 |
| mix-and-match-pro/dress-up | 3 | 0.0000075 | 0.0007820 | 0.0001831 | 10000/10000 |
| mix-and-match-pro/idle | 3 | 0.0000074 | 0.0002899 | 0.0003052 | 10000/10000 |
| mix-and-match-pro/walk | 3 | 0.0000089 | 0.0012550 | 0.0003052 | 10000/10000 |
