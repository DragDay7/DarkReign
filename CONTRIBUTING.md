# Contributing to Dark Reign Reconstruction

Thanks for your interest in contributing! Before opening a pull request, please read the scope rules below so we don't waste your time on changes that don't fit this repository.

## Project Scope & Philosophy

This repository aims to preserve the **original *Dark Reign: The Future of War* (and *Rise of the Shadowhand*) v1.4 experience** as faithfully as possible on modern systems.

### What we accept
- **Bug fixes & stability:** Crash fixes, memory/UB fixes, and reconstruction accuracy improvements.
- **Compatibility & portability:** Windows, SDL2/OpenGL, and PortMaster (ARM64 Linux) support improvements.
- **Subtle Quality-of-Life (QoL) changes:** Small, non-intrusive improvements that fit modern hardware without changing how the game looks, feels, or plays (for example: window/display modes, scaling options, controller/handheld ergonomics, or optional convenience flags).
- **Tests & tooling:** Unit/integration tests, build fixes, and documentation improvements.

### What we do not accept
- **Large overhauls:** Major UI redesigns, gameplay or balance changes, new units/mechanics, modern art/asset replacements, or sweeping rewrites that depart from the original v1.4 experience.

### Forks are welcome
These scope rules apply **only to this repository**. This project is licensed under **GPL-3.0-or-later**—if you want to build a major overhaul, gameplay rebalance, remaster, or total conversion, you are completely free and encouraged to fork the repository and take it in your own direction.

## Pull Request Guidelines

1. **Check scope first:** For anything beyond a small bug fix, open an issue to discuss the change before writing a lot of code.
2. **Keep PRs focused:** One fix or small QoL improvement per pull request makes review faster and cleaner.
3. **Run the tests:** Make sure existing tests pass before submitting:
   ```powershell
   ctest --test-dir artifacts/build -C Release --output-on-failure
   py -3 -B -m unittest discover -s tests
   ```
4. **No copyrighted assets:** Never commit original game binaries, maps, audio, artwork, middleware DLLs, or extracted commercial game data from *Dark Reign*.
5. **License:** By submitting a pull request, you agree that your contribution is licensed under `GPL-3.0-or-later` (matching [LICENSE](LICENSE)).
