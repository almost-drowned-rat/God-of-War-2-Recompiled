# Scripted runs

Each `.args` file is a set of port options that drives the game to a known
point. With `--virtual-time` the run is the same on any machine, under any
load: the same presses land on the same frames and the pictures come out
byte-identical - a regression test, and a way to get somewhere in the game
without playing.

```sh
<exe> <executable> --disc <iso> $(cat games/gow2/port/runs/<run>.args) --frames out/ --frames-every 200
python engine/tools/regress.py --game games/gow2 <run> --gpu            # check against the recorded CRCs
python engine/tools/regress.py --game games/gow2 <run> --gpu --update   # record them (an intended change only)
```

Record runs that reach the game's main places - boot, the menus, gameplay -
and say here what each reaches and at which frames:

| file | reaches | frames |
| --- | --- | --- |
| pgo_gameplay | a fight at 1080p/120 (the gameplay route, from the save on build/memcard_pgo - a copy of memcard_test) - the profile `port.py pgo` builds with (run with PS2HOST_VIF1_JOINED=1, so VIF1's worker and its split are counted) | to 8400 |

`python engine/tools/regress_all.py` runs every one of them (and every other
game's, given their repositories) - before an engine version is tagged.
