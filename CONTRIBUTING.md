# Contributing

Thanks for wanting to help! You don't need to be a programmer. Playing the
game and reporting what breaks is just as useful.

## Reporting bugs

Check the [open issues](https://github.com/DahSidiAbdallah/dorgenark/issues)
first, then open a new one with:

- What happened, and what you expected
- Where you were in the game and what you were doing
- Your graphics card and the resolution you play at
- A screenshot if it's something you can see (F12 takes one)
- `build\last-run.log`, or `install.log` if the install failed

## Suggesting features

Open an issue and describe your idea. For bigger changes, please do this
before you start coding so we can talk about it first.

## Where help is needed

- Performance, especially at high resolutions
- Testing the later chapters
- Testing on different graphics cards, controllers and Windows versions
- Roaming Battles and the European texts, which are still experimental

## Contributing code

1. Fork the repository and create a branch for your change.
2. Set it up with the [build guide](docs/BUILDING.md).
   [How it works](docs/HOW-IT-WORKS.md) and [Hooks](docs/HOOKS.md) explain the
   code and how to change the game's behavior.
3. Make your change and test it in the game. Run `run-tests.bat` too: it
   builds and runs the small tests in [tests/](tests) (made-up data, no game
   files). A feature whose logic can be checked without the game gets a test
   there, with that logic in a `*_logic.h` header as in `src/square_minimap_logic.h`.
4. Open a pull request. Say what it changes and how you tested it. GitHub then
   runs the tests and compiles `src/` with strict warnings (`.github/workflows/checks.yml`).

Please keep each pull request to one change, and make new gameplay features
optional so players can turn them off.

## No game files

Never upload anything from the game: no disc images, extracted files, textures,
music or saves with game data. This applies to issues and pull requests too.
Screenshots are fine.

## License

By contributing, you agree that your work is released under the project's
[GPL-3.0 license](LICENSE).
