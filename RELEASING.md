# Releasing glim

This repository builds and tests every download and puts them in a draft release. [sweethome](https://github.com/clover1417/sweethome) then signs those same files and puts them in the package managers.

1. Raise the version in `CMakeLists.txt` and move the notes in [CHANGELOG.md](CHANGELOG.md) under it. Always use a new number, a published version can't be replaced.
2. Open a pull request. **Verify Glim** builds every download and tries each one on the desktops it supports.
3. Go through the [windows checks](tests/desktops/WINDOWS.md) by hand with the x64 build.
4. Merge it, then tag the commit. The tag has to match the version, and the commit can't have `[skip ci]` in its message, because then github skips the tag too.

   ```sh
   git tag v0.4.0
   git push origin v0.4.0
   ```

5. When that run is done there's a draft on the releases page. Read it and publish it.
6. Tell sweethome to pick it up:

   ```sh
   gh workflow run publish.yml -R clover1417/sweethome -f app=glim -f version=0.4.0
   ```

It checks the files again and waits for your approval before it signs anything. If a step over there fails, see [its own page](https://github.com/clover1417/sweethome/blob/main/RELEASING.md).
