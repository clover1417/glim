# Publishing a Glim update

People get the exact files that were tested. This repository builds and tests them, then [sweethome](https://github.com/clover1417/sweethome) signs them and puts them in the package managers. People who installed 0.3.0 from [glim-dictionary](https://github.com/clover1417/glim-dictionary) get the update from there as well, so nobody has to install Glim again.

## The steps

1. Raise the version in `CMakeLists.txt` and move the notes in [CHANGELOG.md](CHANGELOG.md) under it. A published version is never replaced, so use a new one every time.
2. Open a pull request. **Verify Glim** checks the code, builds every download and tries each one on the desktops it supports.
3. Go through the [Windows checks](tests/desktops/WINDOWS.md) by hand with the x64 build.
4. After merging, tag the commit. The tag has to match the version.

```sh
git tag v0.4.0
git push origin v0.4.0
```

5. When that run is green it holds one artifact called `verified-assets`. Give its run number to sweethome.

```sh
gh workflow run publish.yml -R clover1417/sweethome -f app=glim -f version=0.4.0 -f run=123456789
```

sweethome checks the files again, waits for approval, signs, publishes, then installs from the live addresses on fresh machines. [Its own notes](https://github.com/clover1417/sweethome/blob/main/RELEASING.md) cover what to do when one of those steps stops.
