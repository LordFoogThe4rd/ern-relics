# Changelog

## [1.1.0](https://github.com/demondobf/ern-relics/compare/v1.0.2...v1.1.0) (2026-12-09)


### Features

* **presets:** add shareable preset codes and import dialog ([#21](https://github.com/demondobf/ern-relics/issues/21)) ([7a00519](https://github.com/demondobf/ern-relics/commit/7a00519a7cd7093a91325a9a287b5e9f64336f72))
* **ui:** mark invalid and unsorted equipped relics ([c3df9d7](https://github.com/demondobf/ern-relics/commit/c3df9d7586c4ce76792954c9af8ff28bbb93a76c))
* **ui:** render FMG rich-text colors and ship ME3 Manager config ([e7f8a07](https://github.com/demondobf/ern-relics/commit/e7f8a0753ba7dc3d70e9e5e718b2e75255a39325))


### Bug Fixes

* **ci:** provision the pinned Windows toolchain ([#16](https://github.com/demondobf/ern-relics/issues/16)) ([745f8dd](https://github.com/demondobf/ern-relics/commit/745f8dd94d44ae19e6a1c5e746168e9388748217))
* clean read-only generated files without damaging rebuilds ([ec1064c](https://github.com/demondobf/ern-relics/commit/ec1064c1188fe7280ee52200fbc77d695c510646))
* keep game-test state outside replaceable packages ([ada5aef](https://github.com/demondobf/ern-relics/commit/ada5aef8fd663d0e78611121c3511779d8fc8894))
* **native:** unlock overlay mutex during swap-chain resize ([7e2976c](https://github.com/demondobf/ern-relics/commit/7e2976c1c595594591a974283d17dbd0e5cf28c8))
* normalize Windows aliases before game output containment ([a960f1b](https://github.com/demondobf/ern-relics/commit/a960f1bf339c6d20bf19ee52644bf243a6316f69))
* preserve Unicode paths in ME3 profiles ([0c078d6](https://github.com/demondobf/ern-relics/commit/0c078d6627fc1ec343c9ce5d324428ad1ce06d6c))
* **release:** recover interrupted local publication ([#10](https://github.com/demondobf/ern-relics/issues/10)) ([1939e90](https://github.com/demondobf/ern-relics/commit/1939e90066d4044e5a54b4ffa030d6ad9c55c0f0))
* require AddressSanitizer only for sanitizer builds ([94a85de](https://github.com/demondobf/ern-relics/commit/94a85de892e79abbc433a5f1b1322a982548f8c4))
* reserve development names and preserve frozen prereleases ([a151b78](https://github.com/demondobf/ern-relics/commit/a151b784d3860bf09fcb7a3612bf14dd8302fc35))
* stream command output and keep diagnostics printable ([520bcd5](https://github.com/demondobf/ern-relics/commit/520bcd56aa052eb0a3b39503043a316ec750f9f7))
* **ui:** deduplicate import preset placeholder and helper text ([#25](https://github.com/demondobf/ern-relics/issues/25)) ([51bb10a](https://github.com/demondobf/ern-relics/commit/51bb10af5d18dd55581978d8f9325d52a692cc5e))
* **ui:** refresh icons when accepted rules change ([#11](https://github.com/demondobf/ern-relics/issues/11)) ([6edcc82](https://github.com/demondobf/ern-relics/commit/6edcc82cc9d81c65602df9f38683a4017e18164a))
* **ui:** show when the editor worker stops ([#17](https://github.com/demondobf/ern-relics/issues/17)) ([7264296](https://github.com/demondobf/ern-relics/commit/726429652b2465d6c37ac79c1c396b393c69da76))
* **ui:** update ImGui and handle unloaded-character layouts ([#8](https://github.com/demondobf/ern-relics/issues/8)) ([46776f3](https://github.com/demondobf/ern-relics/commit/46776f32ccbfdd256041e8e22d87018628b375cc))


### Performance Improvements

* **app:** reduce idle regulation reads ([#15](https://github.com/demondobf/ern-relics/issues/15)) ([c7f284d](https://github.com/demondobf/ern-relics/commit/c7f284dd562b4ecf3f2d59eb9b3ec5d0bb296412))
* **ui:** skip drawing offscreen effect results ([#14](https://github.com/demondobf/ern-relics/issues/14)) ([54c05b2](https://github.com/demondobf/ern-relics/commit/54c05b24f3108bb39556841480be3dabb1510c6f))

## [1.0.2](https://github.com/demondobf/ern-relics/compare/v1.0.1...v1.0.2) (2026-11-07)


### Bug Fixes

* support modded relic cache sizes ([#4](https://github.com/demondobf/ern-relics/issues/4)) ([673b5dd](https://github.com/demondobf/ern-relics/commit/673b5dd15202cafddd8c11fa60be3ea14e4d9d8e))

## [1.0.1](https://github.com/demondobf/ern-relics/compare/v1.0.0...v1.0.1) (2026-11-06)


### Bug Fixes

* **build:** default to dev packages and preserve releases ([b2bd3a2](https://github.com/demondobf/ern-relics/commit/b2bd3a2b5e2efe28d6c67d1a833978eba37d17f5))

## 1.0.0

Initial release.
