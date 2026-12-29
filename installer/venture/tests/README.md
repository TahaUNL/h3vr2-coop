# The tests of venture-cli, without Meta

```
pwsh -NoProfile -File build.ps1 -Name venture-cli-test -Times 1 -Also tests\own-server.patch
python tests\run.py            # some six minutes; with --long also the one that waits for five
python tests\measure.py        # what it does when something goes wrong, second by second: some 25 minutes, side by side
```

Nobody may ask Meta for a test, and the tool knows only Meta's addresses. So there are two exes:

| | Is | How it can't reach Meta |
|---|---|---|
| `venture-cli.exe` | the one that goes out | it is started only with `--offline`, or with `HTTPS_PROXY` at a closed port of this PC, or at a proxy of the test that writes down where it wants to go and lets nothing through |
| `venture-cli-test.exe` | the same unchanged source, and `own-server.patch`: 22 lines in the one function by which every connection of the program comes | whatever host is asked for, the connection goes to one port of this PC, past any proxy, and only the certificate of this one run is trusted. Without the port and the certificate it ends at once. It never goes out |

Besides, Windows' own table of connections is read all the time while one of them runs: nothing but 127.0.0.1 may be in it. Each run has a data folder of its own. A Venture that is installed is never touched.

`server.py` is a made-up Meta: sign-in, library, 13 builds, files. It writes down every request and can fail in every place. `Line` in it is the network
between the two: it can be gone in six ways, for as long as a story wants. All names, numbers and keys in it are made up, and after each story they are searched for in what the tool has said and logged. `own-server.patch` is not in the source package.

What they can not show: whether Meta answers as `server.py` does. That was read in Venture's source, not seen.
