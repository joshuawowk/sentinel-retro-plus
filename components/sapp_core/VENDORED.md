# Vendored: Sentinel app core (MIT)

Copied from [sentinel-components](https://github.com/joshuawowk/sentinel-components) at commit
`6a4aaa5` (2026-12-02), the last commit of that repository under the MIT license; see
`../LICENSE-sentinel-components.txt`. This directory stays under the MIT license, changes included.

Changes here since the copy:

- `sapp_init()` no longer erases the NVS when it cannot be opened (`ESP_ERR_NVS_NO_FREE_PAGES`,
  `ESP_ERR_NVS_NEW_VERSION_FOUND`) unless the app runs from the factory partition, that is, was
  flashed on its own. Under a launcher the NVS is shared with the launcher and other apps, so
  the app logs an error and runs without saved settings. This follows later versions of
  sentinel-components, which never erase it.
