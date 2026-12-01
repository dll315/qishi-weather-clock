const { test } = require('node:test');
const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { join } = require('node:path');

const sketch = join(__dirname, '../arduino/08_LVGL_Clock');
const read = (file) => readFileSync(join(sketch, file), 'utf8');

test('daily quote and author use the same larger dedicated font', () => {
  const quote = read('clock_quote.inc');
  for (const label of ['title', 'quoteDateLabel', 'quoteTextLabel', 'quoteAuthorLabel']) {
    assert.match(quote, new RegExp(label + ' = personalLabel\\([^;]*&largeQuoteFont\\);'));
  }
});

test('IP coordinates are validated and sent in QWeather longitude-first format', () => {
  const weather = read('clock_weather.inc');
  assert.match(weather, /cJSON_IsTrue\(success\)/);
  assert.match(weather, /cJSON_IsNumber\(latitude\)/);
  assert.match(weather, /cJSON_IsNumber\(longitude\)/);
  assert.match(weather, /"%.2f,%.2f", lon, lat/);
  assert.match(weather, /resolvedWeatherCity\[0\] == '\\0' \|\| !weatherCityLocalized/);
});

test('weather uses the structured district and city result and renders addresses with broad glyph coverage', () => {
  const weather = read('clock_weather.inc');
  assert.match(weather, /cJSON_GetArrayItem\(.*"location"\), 0\)/);
  assert.match(weather, /cJSON_GetObjectItemCaseSensitive\(place, "adm2"\)/);
  for (const label of ['weatherInfoLocationLabel','weatherTrendLocationLabel']) {
    assert.match(weather, new RegExp('lv_obj_set_style_text_font\\(' + label + ', &music_song_26'));
    assert.match(weather, new RegExp('setPersonalText\\(' + label + ','));
  }
  assert.match(read('web_page.h'), /status\.weather_location_source/);
});

test('weather backend renders location provenance and clears removed manual coordinates', () => {
  const { runInNewContext } = require('node:vm');
  const page = read('web_page.h').replace(/\r\n/g, '\n');
  const start = page.indexOf("      const parts=(status.weather_location||'').split(',');");
  const end = page.indexOf('    }\n  }catch(e)', start);
  assert.ok(start >= 0 && end > start);
  const branch = page.slice(start, end);
  const controls = {
    weatherLongitude: { value: '116.41' }, weatherLatitude: { value: '39.92' },
    weatherLocationState: { textContent: '' }, syncSettingState: () => {},
  };
  runInNewContext(branch, { ...controls, status: {
    weather_location_source: 'ip', weather_city: '北京', weather_location: '',
  } });
  assert.equal(controls.weatherLocationState.textContent, '公网 IP 定位（估算）：北京');
  assert.equal(controls.weatherLongitude.value, '');
  assert.equal(controls.weatherLatitude.value, '');
  runInNewContext(branch, { ...controls, status: {
    weather_location_source: 'manual', weather_city: '洛阳', weather_location: '112.46,34.62',
  } });
  assert.equal(controls.weatherLocationState.textContent, '手动坐标：洛阳');
  assert.equal(controls.weatherLongitude.value, '112.46');
  runInNewContext(branch, { ...controls, status: { weather_location_source: 'unavailable' } });
  assert.match(controls.weatherLocationState.textContent, /定位失败.*重试/);
});

test('large quote glyphs sharpen the resampled mask without a smaller fallback', () => {
  const quote = read('clock_quote.inc');
  assert.match(quote, /alpha\[y \* width \+ x\] = sharpenQuoteAlpha\(/);
  assert.doesNotMatch(quote.match(/const lv_font_t largeQuoteFont = \{[^}]+\}/)[0], /fallback/);
});

test('weather city lookup prefers the city and never appends the district', () => {
  const weather = read('clock_weather.inc');
  const lookup = weather.slice(weather.indexOf('bool fetchWeatherLocationName()'), weather.indexOf('bool fetchWeather()'));
  assert.match(lookup, /cityName = cJSON_IsString\(parent\).*\? parent : name/s);
  assert.doesNotMatch(lookup, /%s · %s/);
});

test('weather refresh snapshots settings and rejects results from a previous configuration', () => {
  const weather = read('clock_weather.inc');
  assert.match(weather, /activeWeatherSettings\.revision == publishedWeatherSettings\.revision/);
  assert.match(weather, /settings\.revision = publishedWeatherSettings\.revision \+ 1/);
  assert.match(weather, /if \(configurationChanged\) activeWeatherSettings = publishedWeatherSettings/);
  for (const name of ['fetchAutomaticWeatherLocation', 'fetchWeatherLocationName', 'fetchWeather',
    'fetchHourlyForecast', 'fetchMinutelyPrecipitation', 'fetchSunriseSunset', 'fetchAirQuality']) {
    const start = weather.indexOf('bool '+name+'()');
    const end = weather.indexOf('\n}', start);
    assert.ok(start>=0 && end>start);
    assert.match(weather.slice(start,end), /if \(!lockCurrentWeatherResult\(\)\) return false/);
  }
});
