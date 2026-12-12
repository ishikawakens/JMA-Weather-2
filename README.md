# JMA Weather 2

Pebble watchface showing the Japan Meteorological Agency (JMA) official weather forecast, with a separate precipitation-probability row for tomorrow.

- Official JMA published forecast (not model data), fetched from the JMA bosai JSON endpoints
- All 142 forecast areas, grouped by prefecture; GPS or manual selection
- Japanese / English display, normal / inverted theme
- Today and tomorrow: weather, precipitation probability, min/max temperatures

Pebble appstore: https://apps.repebble.com/5b23bf409d3e4e0595c6759a

## Building

```sh
pebble build
```

Builds for all seven Pebble platforms (aplite, basalt, chalk, diorite, emery, flint, gabbro) in a single .pbw.

