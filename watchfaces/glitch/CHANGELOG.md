# Changelog

## [1.2.0](https://github.com/JimmyMultani/pebble-watchfaces/compare/glitch-v1.1.4...glitch-v1.2.0) (2026-12-26)


### Features

* Add a "Feels like" temperature complication to Glitch ([#153](https://github.com/JimmyMultani/pebble-watchfaces/issues/153)) ([ca84107](https://github.com/JimmyMultani/pebble-watchfaces/commit/ca84107ca389b67ca25ac436eb7bc5aeb2377e27))
* Add a Feels like temperature complication to Glitch ([ca84107](https://github.com/JimmyMultani/pebble-watchfaces/commit/ca84107ca389b67ca25ac436eb7bc5aeb2377e27)), refs [#152](https://github.com/JimmyMultani/pebble-watchfaces/issues/152)
* Add a High/low temperature complication to Glitch ([#168](https://github.com/JimmyMultani/pebble-watchfaces/issues/168)) ([2dba76f](https://github.com/JimmyMultani/pebble-watchfaces/commit/2dba76faaff9aec9eac7225cbeb19a9a4fbbd39e)), refs [#159](https://github.com/JimmyMultani/pebble-watchfaces/issues/159)
* Add a Sunrise/sunset complication to Glitch ([#167](https://github.com/JimmyMultani/pebble-watchfaces/issues/167)) ([d581cd1](https://github.com/JimmyMultani/pebble-watchfaces/commit/d581cd1d5e207ba4eb993c7e0449e6b8909f76e8)), refs [#158](https://github.com/JimmyMultani/pebble-watchfaces/issues/158)


### Performance Improvements

* Share one frame timer between the Glitch minute glitch and heart pulse ([#155](https://github.com/JimmyMultani/pebble-watchfaces/issues/155)) ([9cdb5c3](https://github.com/JimmyMultani/pebble-watchfaces/commit/9cdb5c30dc3efd5354baa33813cf4be03a3e31c1)), refs [#151](https://github.com/JimmyMultani/pebble-watchfaces/issues/151)

## [1.1.4](https://github.com/JimmyMultani/pebble-watchfaces/compare/glitch-v1.1.3...glitch-v1.1.4) (2026-12-13)


### Performance Improvements

* Batch Glitch step and heart-rate repaints into the minute tick ([#149](https://github.com/JimmyMultani/pebble-watchfaces/issues/149)) ([ac69b2d](https://github.com/JimmyMultani/pebble-watchfaces/commit/ac69b2d91c11b9302755e7230fc48ef51252aaf1)), closes [#147](https://github.com/JimmyMultani/pebble-watchfaces/issues/147)
* Pause Glitch animations while the wearer is asleep ([#148](https://github.com/JimmyMultani/pebble-watchfaces/issues/148)) ([6794ef6](https://github.com/JimmyMultani/pebble-watchfaces/commit/6794ef6d90a10016eda3db385a463855fd7ebd6e)), closes [#146](https://github.com/JimmyMultani/pebble-watchfaces/issues/146)

## [1.1.3](https://github.com/JimmyMultani/pebble-watchfaces/compare/glitch-v1.1.2...glitch-v1.1.3) (2026-11-16)


### Performance Improvements

* Deduplicate Glitch weather fetches on launch ([#132](https://github.com/JimmyMultani/pebble-watchfaces/issues/132)) ([f1513e7](https://github.com/JimmyMultani/pebble-watchfaces/commit/f1513e73281584328e3a73b4ee38c8e0d7b33e8d)), closes [#130](https://github.com/JimmyMultani/pebble-watchfaces/issues/130)
* Only redraw Glitch when a visible health or battery value changes ([#131](https://github.com/JimmyMultani/pebble-watchfaces/issues/131)) ([3f5e48a](https://github.com/JimmyMultani/pebble-watchfaces/commit/3f5e48a7d5ec90f0c58df82ce371f6cf1441d650)), closes [#129](https://github.com/JimmyMultani/pebble-watchfaces/issues/129)

## [1.1.2](https://github.com/JimmyMultani/pebble-watchfaces/compare/glitch-v1.1.1...glitch-v1.1.2) (2026-09-04)


### Performance Improvements

* Cache per-slot text measurement instead of recomputing every redraw ([#107](https://github.com/JimmyMultani/pebble-watchfaces/issues/107)) ([cd05f15](https://github.com/JimmyMultani/pebble-watchfaces/commit/cd05f154ffde6958d397547aded39e5055ea0361))
* Skip retint_icons when a settings save resends colors unchanged ([#106](https://github.com/JimmyMultani/pebble-watchfaces/issues/106)) ([325139e](https://github.com/JimmyMultani/pebble-watchfaces/commit/325139e01bf00e88f9556b9b29a6e8fc1c07f8db))

## [1.1.1](https://github.com/JimmyMultani/pebble-watchfaces/compare/glitch-v1.1.0...glitch-v1.1.1) (2026-08-26)


### Bug Fixes

* Refetch weather immediately when Fahrenheit toggle changes ([#99](https://github.com/JimmyMultani/pebble-watchfaces/issues/99)) ([138ea9a](https://github.com/JimmyMultani/pebble-watchfaces/commit/138ea9a9fe0d18443cdd0d2e323aaa6883e98f89))

## [1.1.0](https://github.com/JimmyMultani/pebble-watchfaces/compare/glitch-v1.0.2...glitch-v1.1.0) (2026-08-25)


### Features

* Add Glitch's app menu icon ([#98](https://github.com/JimmyMultani/pebble-watchfaces/issues/98)) ([1f07ac3](https://github.com/JimmyMultani/pebble-watchfaces/commit/1f07ac3cd2d1ede189d2bd4364fed2b916696717))


### Performance Improvements

* Avoid retinting icons twice when a settings save changes both colors ([#94](https://github.com/JimmyMultani/pebble-watchfaces/issues/94)) ([295b0e1](https://github.com/JimmyMultani/pebble-watchfaces/commit/295b0e152a74895ab9d8149cca647aa3c803f2ef))
* Scope health_handler's refresh to the HealthEventType that fired ([#96](https://github.com/JimmyMultani/pebble-watchfaces/issues/96)) ([10fcf2c](https://github.com/JimmyMultani/pebble-watchfaces/commit/10fcf2ca6a862f4d3cfe9d0a229725f7c17b6cb4))

## [1.0.2](https://github.com/JimmyMultani/pebble-watchfaces/compare/glitch-v1.0.1...glitch-v1.0.2) (2026-08-21)


### Bug Fixes

* Cancel other weather-icon animation timers when the icon changes mid-animation ([#88](https://github.com/JimmyMultani/pebble-watchfaces/issues/88)) ([540feb9](https://github.com/JimmyMultani/pebble-watchfaces/commit/540feb99ef71e0cb63205f2ec7daf23a06e492fc))
* Drop the "F" suffix from the weather badge ([#85](https://github.com/JimmyMultani/pebble-watchfaces/issues/85)) ([72965f8](https://github.com/JimmyMultani/pebble-watchfaces/commit/72965f81b63d1d36c4cdcc8a096786aa2d9c6e81))
* Drop the "F" suffix from the weather badge's Fahrenheit reading ([72965f8](https://github.com/JimmyMultani/pebble-watchfaces/commit/72965f81b63d1d36c4cdcc8a096786aa2d9c6e81))
* Persist Glitch settings to watch storage across app relaunches ([#91](https://github.com/JimmyMultani/pebble-watchfaces/issues/91)) ([e31390d](https://github.com/JimmyMultani/pebble-watchfaces/commit/e31390d710e43921caf68aff6c2f2bb09d65d5cd))


### Performance Improvements

* Cache narrow badge column center instead of recomputing every redraw ([#86](https://github.com/JimmyMultani/pebble-watchfaces/issues/86)) ([76cb6b0](https://github.com/JimmyMultani/pebble-watchfaces/commit/76cb6b0442423b6ed2ace42d1ede2ad7b8fea285))

## [1.0.1](https://github.com/JimmyMultani/pebble-watchfaces/compare/glitch-v1.0.0...glitch-v1.0.1) (2026-08-21)


### Bug Fixes

* Glitch shows Celsius temperature mislabeled as Fahrenheit ([#83](https://github.com/JimmyMultani/pebble-watchfaces/issues/83)) ([f4b17b0](https://github.com/JimmyMultani/pebble-watchfaces/commit/f4b17b0b9738b55a21c3e5a4d10609cce20d1988))

## 1.0.0 (2026-08-18)


### Features

* Animate cloudy weather icon on data refresh ([#73](https://github.com/JimmyMultani/pebble-watchfaces/issues/73)) ([1ea5f14](https://github.com/JimmyMultani/pebble-watchfaces/commit/1ea5f148c42940986d963f4a8a84ee3a9926ed9b))
* Animate generic weather icon on data refresh ([#74](https://github.com/JimmyMultani/pebble-watchfaces/issues/74)) ([5d6ccab](https://github.com/JimmyMultani/pebble-watchfaces/commit/5d6ccabab352f98da90dd7bf3b4ecbbd0ebb347c))
* Animate heavy-rain weather icon on data refresh ([#67](https://github.com/JimmyMultani/pebble-watchfaces/issues/67)) ([79488c5](https://github.com/JimmyMultani/pebble-watchfaces/commit/79488c59e31713c450e84e37169b23484bc8d471))
* Animate heavy-snow weather icon on data refresh ([#69](https://github.com/JimmyMultani/pebble-watchfaces/issues/69)) ([c790306](https://github.com/JimmyMultani/pebble-watchfaces/commit/c7903060b353a964b140a420a32623691f6c7178))
* Animate light-rain weather icon on data refresh ([#66](https://github.com/JimmyMultani/pebble-watchfaces/issues/66)) ([e455c8d](https://github.com/JimmyMultani/pebble-watchfaces/commit/e455c8da849a86bc3a80990f166a7962a8e4c26e))
* Animate light-snow weather icon on data refresh ([#68](https://github.com/JimmyMultani/pebble-watchfaces/issues/68)) ([cd4161e](https://github.com/JimmyMultani/pebble-watchfaces/commit/cd4161efc0d5fcceadc58fe8d7b662b2252dbb92))
