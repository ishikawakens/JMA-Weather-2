// JMA Weather watchface - phone side (GPS version)
// Locates the phone, picks the nearest JMA forecast point, and sends
// today's / tomorrow's summary from the official JMA forecast JSON.
var POINTS = require('./points');

function areaStrEN(t) {
  var s = t[5] + ' ' + t[9];
  if (s.length > 18) s = (t[9].length <= 18) ? t[9] : t[5];
  return s.toUpperCase();
}
function areaStrJP(t) {
  var core = t[8].replace(/[県府都]$/, '');
  return (t[7].indexOf(core) === 0) ? t[7] : t[8] + t[7];
}

var DEFAULT_POINT = null;
for (var i = 0; i < POINTS.length; i++) {
  if (POINTS[i][2] === '44132') DEFAULT_POINT = POINTS[i]; // Tokyo
}
var target = DEFAULT_POINT;

// ---------- Settings (config page) ----------
var settings = { mode: 'gps', point: '44132', lang: 'en', theme: 'normal' };
try {
  var savedSettings = JSON.parse(localStorage.getItem('jmaSettings') || 'null');
  if (savedSettings) settings = savedSettings;
} catch (e) { /* ignore */ }

function saveSettings() {
  try { localStorage.setItem('jmaSettings', JSON.stringify(settings)); }
  catch (e) { /* ignore */ }
}

function applyManualTarget() {
  for (var i = 0; i < POINTS.length; i++) {
    if (POINTS[i][2] === settings.point) { target = POINTS[i]; return; }
  }
}

function refresh() {
  if (settings.mode === 'manual') {
    applyManualTarget();
    fetchWeather();
  } else {
    locateAndFetch();
  }
}

function pad(n) { return (n < 10 ? '0' : '') + n; }
function dateKey(d) {
  return d.getFullYear() + '-' + pad(d.getMonth() + 1) + '-' + pad(d.getDate());
}
function toInt(v) {
  var n = parseInt(v, 10);
  return isNaN(n) ? -999 : n;
}

function nearestPoint(lat, lon) {
  var best = DEFAULT_POINT, bestD = 1e18;
  for (var i = 0; i < POINTS.length; i++) {
    var dLat = POINTS[i][3] - lat;
    var dLon = (POINTS[i][4] - lon) * Math.cos(lat * Math.PI / 180);
    var d = dLat * dLat + dLon * dLon;
    if (d < bestD) { bestD = d; best = POINTS[i]; }
  }
  return best;
}

function locateAndFetch() {
  if (!navigator.geolocation) { fetchWeather(); return; }
  var done = false;
  var watchdog = setTimeout(function() {
    if (!done) { done = true; console.log('GPS watchdog: fetching anyway'); fetchWeather(); }
  }, 8000);
  navigator.geolocation.getCurrentPosition(function(pos) {
    if (done) return;
    done = true; clearTimeout(watchdog);
    target = nearestPoint(pos.coords.latitude, pos.coords.longitude);
    console.log('GPS -> ' + target[5] + ' (' + target[0] + ')');
    fetchWeather();
  }, function(err) {
    if (done) return;
    done = true; clearTimeout(watchdog);
    console.log('GPS failed (' + err.code + '), using Tokyo');
    target = DEFAULT_POINT;
    fetchWeather();
  }, { timeout: 15000, maximumAge: 600000 });
}

// The published forecast only changes at the 05:00 / 11:00 / 17:00
// editions, so cache one edition (slimmed to the target area) and
// reuse it until the next edition or until the area changes. The
// AMeDAS current temperature is still fetched on every request.
function editionStart(d) {
  var start = new Date(d.getFullYear(), d.getMonth(), d.getDate(), 17, 0, 0);
  if (d.getHours() >= 17) return start;
  start.setHours(11, 0, 0);
  if (d.getHours() >= 11) return start;
  start.setHours(5, 0, 0);
  if (d.getHours() >= 5) return start;
  start.setDate(start.getDate() - 1);
  start.setHours(17, 0, 0);
  return start;
}

function forecastAreaKey() { return target[0] + '/' + target[1] + '/' + target[2]; }

function pickByCode(series, code) {
  for (var i = 0; i < series.areas.length; i++) {
    if (series.areas[i].area.code === code) return series.areas[i];
  }
  return series.areas[0];
}

function slimData(data) {
  var short = data[0], weekly = data[1];
  var ai = areaIndex(short.timeSeries[0], target[1]);
  var slimShort = {
    reportDatetime: short.reportDatetime,
    timeSeries: [
      { timeDefines: short.timeSeries[0].timeDefines, areas: [short.timeSeries[0].areas[ai]] },
      { timeDefines: short.timeSeries[1].timeDefines, areas: [short.timeSeries[1].areas[ai]] },
      { timeDefines: short.timeSeries[2].timeDefines, areas: [pickByCode(short.timeSeries[2], target[2])] }
    ]
  };
  var slimWeekly = null;
  if (weekly) {
    var wi = areaIndex(weekly.timeSeries[0], target[1]);
    slimWeekly = {
      reportDatetime: weekly.reportDatetime,
      timeSeries: [
        { timeDefines: weekly.timeSeries[0].timeDefines, areas: [weekly.timeSeries[0].areas[wi]] },
        { timeDefines: weekly.timeSeries[1].timeDefines, areas: [pickByCode(weekly.timeSeries[1], target[2])] }
      ]
    };
  }
  return [slimShort, slimWeekly];
}

function fetchWeather() {
  try {
    var cache = JSON.parse(localStorage.getItem('jmaForecastCache') || 'null');
    if (cache && cache.slim && cache.area === forecastAreaKey() &&
        Date.parse(cache.report) >= editionStart(new Date()).getTime()) {
      console.log('Forecast cache hit (edition ' + cache.report + ')');
      sendSummary(cache.slim);
      return;
    }
  } catch (e) { console.log('cache check error: ' + e); }
  fetchWeatherTry(0);
}

function fetchWeatherTry(attempt) {
  var url = 'https://www.jma.go.jp/bosai/forecast/data/forecast/' +
            target[0] + '.json';
  var xhr = new XMLHttpRequest();
  xhr.open('GET', url, true);
  xhr.timeout = 20000;
  function retry(why) {
    console.log('JMA fetch ' + why + ' (attempt ' + attempt + ')');
    if (attempt < 1) setTimeout(function() { fetchWeatherTry(attempt + 1); }, 3000);
  }
  xhr.onload = function() {
    try {
      var data = JSON.parse(xhr.responseText);
      try {
        localStorage.setItem('jmaForecastCache', JSON.stringify({
          area: forecastAreaKey(), report: data[0].reportDatetime,
          slim: slimData(data)
        }));
      } catch (e2) { console.log('cache save error: ' + e2); }
      sendSummary(data);
    } catch (e) {
      retry('parse error: ' + e);
    }
  };
  xhr.onerror = function() { retry('failed'); };
  xhr.ontimeout = function() { retry('timed out'); };
  xhr.send();
}

function areaIndex(series, code) {
  for (var i = 0; i < series.areas.length; i++) {
    if (series.areas[i].area.code === code) return i;
  }
  return 0;
}

// Secondary weather of a combined forecast, parsed from the JMA
// weather text, e.g. "くもり　後　雨" or "晴れ　時々　くもり".
// Encoded as category * 2 + (1 for a "nochi" change later in the day,
// 0 for "tokidoki" / "ichiji"). Returns -1 for a single weather.
function laterCategory(text) {
  if (!text) return -1;
  var tokens = text.split('　');
  var armed = 0; // 1 = nochi, 2 = tokidoki / ichiji
  for (var i = 0; i < tokens.length; i++) {
    var t = tokens[i];
    if (t === '後' || t === '夜は' || /から$/.test(t)) {
      if (!armed) armed = 1;
      continue;
    }
    if (t === '時々' || t === '一時') {
      if (!armed) armed = 2;
      continue;
    }
    if (!armed) continue;
    var best = -1, bestPos = 1e9;
    var cand = [['晴', 1], ['くもり', 2], ['曇', 2], ['雨', 3], ['雪', 4]];
    for (var j = 0; j < cand.length; j++) {
      var p = t.indexOf(cand[j][0]);
      if (p >= 0 && p < bestPos) { bestPos = p; best = cand[j][1]; }
    }
    if (best > 0) return best * 2 + (armed === 1 ? 1 : 0);
  }
  return -1;
}

function fetchAmedasTemp(pointCode, done) {
  var xhr = new XMLHttpRequest();
  xhr.onload = function() {
    try {
      var latest = xhr.responseText.replace(/\s/g, '');
      var ymd = latest.slice(0, 4) + latest.slice(5, 7) + latest.slice(8, 10);
      var hh = parseInt(latest.slice(11, 13), 10);
      var block = ('0' + Math.floor(hh / 3) * 3).slice(-2);
      var x2 = new XMLHttpRequest();
      x2.onload = function() {
        try {
          var data = JSON.parse(x2.responseText);
          var keys = Object.keys(data).sort();
          var temp = null;
          for (var i = keys.length - 1; i >= 0; i--) {
            var e = data[keys[i]];
            if (e && e.temp && typeof e.temp[0] === 'number') {
              temp = e.temp[0];
              break;
            }
          }
          done(temp);
        } catch (err) { done(null); }
      };
      x2.onerror = function() { done(null); };
      x2.open('GET', 'https://www.jma.go.jp/bosai/amedas/data/point/' +
              pointCode + '/' + ymd + '_' + block + '.json');
      x2.send();
    } catch (err) { done(null); }
  };
  xhr.onerror = function() { done(null); };
  xhr.open('GET', 'https://www.jma.go.jp/bosai/amedas/data/latest_time.txt');
  xhr.send();
}

var CODE_PHRASE = {
  100:'晴',101:'晴時々曇',102:'晴一時雨',103:'晴時々雨',104:'晴一時雪',105:'晴時々雪',
  106:'晴一時雨か雪',107:'晴時々雨か雪',108:'晴一時雨か雷雨',110:'晴後時々曇',111:'晴後曇',
  112:'晴後一時雨',113:'晴後時々雨',114:'晴後雨',115:'晴後一時雪',116:'晴後時々雪',117:'晴後雪',
  118:'晴後雨か雪',119:'晴後雨か雷雨',120:'晴朝夕一時雨',121:'晴朝の内一時雨',122:'晴夕方一時雨',
  123:'晴山沿い雷雨',124:'晴山沿い雪',125:'晴午後は雷雨',126:'晴昼頃から雨',127:'晴夕方から雨',
  128:'晴夜は雨',130:'朝の内霧後晴',131:'晴明け方霧',132:'晴朝夕曇',140:'晴時々雨で雷を伴う',
  160:'晴一時雪か雨',170:'晴時々雪か雨',181:'晴後雪か雨',
  200:'曇',201:'曇時々晴',202:'曇一時雨',203:'曇時々雨',204:'曇一時雪',205:'曇時々雪',
  206:'曇一時雨か雪',207:'曇時々雨か雪',208:'曇一時雨か雷雨',209:'霧',210:'曇後時々晴',
  211:'曇後晴',212:'曇後一時雨',213:'曇後時々雨',214:'曇後雨',215:'曇後一時雪',216:'曇後時々雪',
  217:'曇後雪',218:'曇後雨か雪',219:'曇後雨か雷雨',220:'曇朝夕一時雨',221:'曇朝の内一時雨',
  222:'曇夕方一時雨',223:'曇日中時々晴',224:'曇昼頃から雨',225:'曇夕方から雨',226:'曇夜は雨',
  228:'曇昼頃から雪',229:'曇夕方から雪',230:'曇夜は雪',231:'曇海上海岸は霧か霧雨',
  240:'曇時々雨で雷を伴う',250:'曇時々雪で雷を伴う',260:'曇一時雪か雨',270:'曇時々雪か雨',281:'曇後雪か雨',
  300:'雨',301:'雨時々晴',302:'雨時々止む',303:'雨時々雪',304:'雨か雪',306:'大雨',
  308:'雨で暴風を伴う',309:'雨一時雪',311:'雨後晴',313:'雨後曇',314:'雨後時々雪',315:'雨後雪',
  316:'雨か雪後晴',317:'雨か雪後曇',320:'朝の内雨後晴',321:'朝の内雨後曇',322:'雨朝晩一時雪',
  323:'雨昼頃から晴',324:'雨夕方から晴',325:'雨夜は晴',326:'雨夕方から雪',327:'雨夜は雪',
  328:'雨一時強く降る',329:'雨一時みぞれ',340:'雪か雨',350:'雨で雷を伴う',361:'雪か雨後晴',371:'雪か雨後曇',
  400:'雪',401:'雪時々晴',402:'雪時々止む',403:'雪時々雨',405:'大雪',406:'風雪強い',407:'暴風雪',
  409:'雪一時雨',411:'雪後晴',413:'雪後曇',414:'雪後雨',420:'朝の内雪後晴',421:'朝の内雪後曇',
  422:'雪昼頃から雨',423:'雪夕方から雨',425:'雪一時強く降る',426:'雪後みぞれ',427:'雪一時みぞれ',450:'雪で雷を伴う'
};

// Official English telop labels for the same codes, lightly
// compacted for the small screen.
var CODE_PHRASE_EN = {
  100:'CLEAR', 101:'PARTLY CLOUDY',
  102:'CLEAR, OCCASIONAL SCATTERED SHOWERS', 103:'CLEAR, FREQUENT SCATTERED SHOWERS',
  104:'CLEAR, SNOW FLURRIES', 105:'CLEAR, FREQUENT SNOW FLURRIES',
  106:'CLEAR, OCCASIONAL SCATTERED SHOWERS OR SNOW FLURRIES', 107:'CLEAR, FREQUENT SCATTERED SHOWERS OR SNOW FLURRIES',
  108:'CLEAR, OCCASIONAL SCATTERED SHOWERS AND/OR THUNDER', 110:'CLEAR, PARTLY CLOUDY LATER',
  111:'CLEAR, CLOUDY LATER', 112:'CLEAR, OCCASIONAL SCATTERED SHOWERS LATER',
  113:'CLEAR, FREQUENT SCATTERED SHOWERS LATER', 114:'CLEAR, RAIN LATER',
  115:'CLEAR, OCCASIONAL SNOW FLURRIES LATER', 116:'CLEAR, FREQUENT SNOW FLURRIES LATER',
  117:'CLEAR, SNOW LATER', 118:'CLEAR, RAIN OR SNOW LATER',
  119:'CLEAR, RAIN AND/OR THUNDER LATER', 120:'OCCASIONAL SCATTERED SHOWERS IN THE MORNING AND EVENING, CLEAR DURING THE DAY',
  121:'OCCASIONAL SCATTERED SHOWERS IN THE MORNING, CLEAR DURING THE DAY', 122:'CLEAR, OCCASIONAL SCATTERED SHOWERS IN THE EVENING',
  123:'CLEAR IN THE PLAINS, RAIN AND THUNDER NEAR MOUNTAINOUS AREAS', 124:'CLEAR IN THE PLAINS, SNOW NEAR MOUNTAINOUS AREAS',
  125:'CLEAR, RAIN AND THUNDER IN THE AFTERNOON', 126:'CLEAR, RAIN IN THE AFTERNOON',
  127:'CLEAR, RAIN IN THE EVENING', 128:'CLEAR, RAIN IN THE NIGHT',
  130:'FOG IN THE MORNING, CLEAR LATER', 131:'FOG AROUND DAWN, CLEAR LATER',
  132:'CLOUDY IN THE MORNING AND EVENING, CLEAR DURING THE DAY', 140:'CLEAR, FREQUENT SCATTERED SHOWERS AND THUNDER',
  160:'CLEAR, SNOW FLURRIES OR OCCASIONAL SCATTERED SHOWERS', 170:'CLEAR, FREQUENT SNOW FLURRIES OR SCATTERED SHOWERS',
  181:'CLEAR, SNOW OR RAIN LATER', 200:'CLOUDY',
  201:'MOSTLY CLOUDY', 202:'CLOUDY, OCCASIONAL SCATTERED SHOWERS',
  203:'CLOUDY, FREQUENT SCATTERED SHOWERS', 204:'CLOUDY, OCCASIONAL SNOW FLURRIES',
  205:'CLOUDY, FREQUENT SNOW FLURRIES', 206:'CLOUDY, OCCASIONAL SCATTERED SHOWERS OR SNOW FLURRIES',
  207:'CLOUDY, FREQUENT SCATTERED SHOWERS OR SNOW FLURRIES', 208:'CLOUDY, OCCASIONAL SCATTERED SHOWERS AND/OR THUNDER',
  209:'FOG', 210:'CLOUDY, PARTLY CLOUDY LATER',
  211:'CLOUDY, CLEAR LATER', 212:'CLOUDY, OCCASIONAL SCATTERED SHOWERS LATER',
  213:'CLOUDY, FREQUENT SCATTERED SHOWERS LATER', 214:'CLOUDY, RAIN LATER',
  215:'CLOUDY, SNOW FLURRIES LATER', 216:'CLOUDY, FREQUENT SNOW FLURRIES LATER',
  217:'CLOUDY, SNOW LATER', 218:'CLOUDY, RAIN OR SNOW LATER',
  219:'CLOUDY, RAIN AND/OR THUNDER LATER', 220:'OCCASIONAL SCATTERED SHOWERS IN THE MORNING AND EVENING, CLOUDY DURING THE DAY',
  221:'CLOUDY, OCCASIONAL SCATTERED SHOWERS IN THE MORNING', 222:'CLOUDY, OCCASIONAL SCATTERED SHOWERS IN THE EVENING',
  223:'CLOUDY IN THE MORNING AND EVENING, PARTLY CLOUDY DURING THE DAY', 224:'CLOUDY, RAIN IN THE AFTERNOON',
  225:'CLOUDY, RAIN IN THE EVENING', 226:'CLOUDY, RAIN IN THE NIGHT',
  228:'CLOUDY, SNOW IN THE AFTERNOON', 229:'CLOUDY, SNOW IN THE EVENING',
  230:'CLOUDY, SNOW IN THE NIGHT', 231:'CLOUDY, FOG OR DRIZZLING ON THE SEA AND NEAR SEASHORE',
  240:'CLOUDY, FREQUENT SCATTERED SHOWERS AND THUNDER', 250:'CLOUDY, FREQUENT SNOW AND THUNDER',
  260:'CLOUDY, SNOW FLURRIES OR OCCASIONAL SCATTERED SHOWERS', 270:'CLOUDY, FREQUENT SNOW FLURRIES OR SCATTERED SHOWERS',
  281:'CLOUDY, SNOW OR RAIN LATER', 300:'RAIN',
  301:'RAIN, PARTLY CLOUDY', 302:'SHOWERS THROUGHOUT THE DAY',
  303:'RAIN, FREQUENT SNOW FLURRIES', 304:'RAIN OR SNOW',
  306:'HEAVY RAIN', 308:'RAIN STORM',
  309:'RAIN, OCCASIONAL SNOW', 311:'RAIN, CLEAR LATER',
  313:'RAIN, CLOUDY LATER', 314:'RAIN, FREQUENT SNOW FLURRIES LATER',
  315:'RAIN, SNOW LATER', 316:'RAIN OR SNOW, CLEAR LATER',
  317:'RAIN OR SNOW, CLOUDY LATER', 320:'RAIN IN THE MORNING, CLEAR LATER',
  321:'RAIN IN THE MORNING, CLOUDY LATER', 322:'OCCASIONAL SNOW IN THE MORNING AND EVENING, RAIN DURING THE DAY',
  323:'RAIN, CLEAR IN THE AFTERNOON', 324:'RAIN, CLEAR IN THE EVENING',
  325:'RAIN, CLEAR IN THE NIGHT', 326:'RAIN, SNOW IN THE EVENING',
  327:'RAIN, SNOW IN THE NIGHT', 328:'RAIN, EXPECT OCCASIONAL HEAVY RAINFALL',
  329:'RAIN, OCCASIONAL SLEET', 340:'SNOW OR RAIN',
  350:'RAIN AND THUNDER', 361:'SNOW OR RAIN, CLEAR LATER',
  371:'SNOW OR RAIN, CLOUDY LATER', 400:'SNOW',
  401:'SNOW, FREQUENT CLEAR', 402:'SNOW THROUGHOUT THE DAY',
  403:'SNOW, FREQUENT SCATTERED SHOWERS', 405:'HEAVY SNOW',
  406:'SNOW STORM', 407:'HEAVY SNOW STORM',
  409:'SNOW, OCCASIONAL SCATTERED SHOWERS', 411:'SNOW, CLEAR LATER',
  413:'SNOW, CLOUDY LATER', 414:'SNOW, RAIN LATER',
  420:'SNOW IN THE MORNING, CLEAR LATER', 421:'SNOW IN THE MORNING, CLOUDY LATER',
  422:'SNOW, RAIN IN THE AFTERNOON', 423:'SNOW, RAIN IN THE EVENING',
  425:'SNOW, EXPECT OCCASIONAL HEAVY SNOWFALL', 426:'SNOW, SLEET LATER',
  427:'SNOW, OCCASIONAL SLEET', 450:'SNOW AND THUNDER'
};
function phraseEn(code) {
  var p = CODE_PHRASE_EN[code];
  if (!p) return '';
  p = p.replace(/OCCASIONAL SCATTERED SHOWERS/g, 'OCCASIONAL SHOWERS');
  p = p.replace(/FREQUENT SCATTERED SHOWERS/g, 'FREQUENT SHOWERS');
  p = p.replace(/SCATTERED SHOWERS/g, 'SHOWERS');
  p = p.replace(/\s+/g, ' ').replace(/,\s*$/, '');
  return p;
}

// Secondary weather for a code, from the code's own telop label:
// category * 2 + (1 for a "nochi"-style change). The raw forecast
// text is unreliable for this (it may say 朝晩 instead of 時々),
// while the code's meaning is fixed.
function phraseFor(code) {
  var p = CODE_PHRASE[code];
  if (!p) return '';
  // The iteration mark U+3005 is not in the watch font, so write
  // tokidoki with a repeated kanji instead (a standard print style).
  return p.replace(/曇/g, '曇り').replace(/晴/g, '晴れ').replace(/々/g, 'どき');
}

function cat2ForCode(code) {
  var ph = phraseFor(code);
  if (!ph) return -1;
  function catAfter(pos) {
    var rest = ph.substring(pos);
    if (rest.indexOf('晴れ') === 0) return 1;
    if (rest.indexOf('曇り') === 0) return 2;
    if (rest.indexOf('雨') === 0) return 3;
    if (rest.indexOf('雪') === 0) return 4;
    return -1;
  }
  function findAfter(token) {
    var i = ph.indexOf(token);
    if (i < 0) return -1;
    // the weather word may follow a little later (e.g. 後一時雨, 後時どき雪)
    var rest = ph.substring(i + token.length);
    var words = ['晴れ', '曇り', '雨', '雪'];
    for (var k = 0; k < words.length; k++) {
      var j = rest.indexOf(words[k]);
      if (j >= 0 && j <= 2) return catAfter(i + token.length + j);
    }
    return -1;
  }
  // A weather word right after a change marker is a full changeover
  // (nochi, odd encoding); when 'occasional' intervenes (e.g. 後一時雨,
  // 後時どき雪) the secondary weather is only occasional, so use the
  // badge encoding instead.
  function findChange(token) {
    var i = ph.indexOf(token);
    if (i < 0) return -1;
    var rest = ph.substring(i + token.length);
    var words = ['晴れ', '曇り', '雨', '雪'];
    for (var k = 0; k < words.length; k++) {
      var j = rest.indexOf(words[k]);
      if (j >= 0 && j <= 2) {
        var between = rest.substring(0, j);
        var cat = catAfter(i + token.length + j);
        if (between.indexOf('一時') >= 0 || between.indexOf('時どき') >= 0) return cat * 2;
        return cat * 2 + 1;
      }
    }
    return -1;
  }
  var c = findChange('後');
  if (c > 0) return c;
  c = findChange('から');
  if (c > 0) return c;
  c = findChange('夜は');
  if (c > 0) return c;
  var tokens = ['時どき', '一時', '朝晩'];
  for (var t = 0; t < tokens.length; t++) {
    c = findAfter(tokens[t]);
    if (c > 0) return c * 2;
  }
  c = findAfter('か');
  if (c > 0) return c * 2;
  return -1;
}

function sendSummary(data) {
  var short = data[0];
  var areaIdx = areaIndex(short.timeSeries[0], target[1]);
  var codes = short.timeSeries[0].areas[areaIdx].weatherCodes;

  // Align the short series by date: in the 17:00 edition the series
  // starts on the publication day, so after midnight position [0] is
  // yesterday, [1] is today and [2] is tomorrow.
  var now0 = new Date();
  var tKey0 = dateKey(now0);
  var tmKey0 = dateKey(new Date(now0.getTime() + 24 * 60 * 60 * 1000));
  var codeByDate = {};
  for (var ci = 0; ci < short.timeSeries[0].timeDefines.length; ci++) {
    codeByDate[dateKey(new Date(Date.parse(short.timeSeries[0].timeDefines[ci])))] = toInt(codes[ci]);
  }
  var codeToday = (codeByDate[tKey0] !== undefined) ? codeByDate[tKey0] : toInt(codes[0]);
  var codeTomorrow = (codeByDate[tmKey0] !== undefined) ? codeByDate[tmKey0] : toInt(codes[1]);

  // Weekly fallbacks: the short series loses tomorrow's temperatures
  // and pops in the 17:00 edition, but the weekly series keeps them.
  var wPops = {}, wMin = {}, wMax = {};
  var weekly = data[1];
  if (weekly) {
    var wIdx = areaIndex(weekly.timeSeries[0], target[1]);
    var wArea = weekly.timeSeries[0].areas[wIdx];
    var wTemp = null;
    for (var m = 0; m < weekly.timeSeries[1].areas.length; m++) {
      if (weekly.timeSeries[1].areas[m].area.code === target[2]) wTemp = weekly.timeSeries[1].areas[m];
    }
    for (var wi = 0; wi < weekly.timeSeries[0].timeDefines.length; wi++) {
      var wk = dateKey(new Date(Date.parse(weekly.timeSeries[0].timeDefines[wi])));
      wPops[wk] = toInt(wArea.pops[wi]);
      if (wTemp) { wMin[wk] = toInt(wTemp.tempsMin[wi]); wMax[wk] = toInt(wTemp.tempsMax[wi]); }
    }
  }

  // 6-hour precipitation probabilities, grouped by local date
  var popsSeries = short.timeSeries[1];
  var popArea = popsSeries.areas[areaIdx];
  var blocks = {};
  var order = [];
  for (var i = 0; i < popsSeries.timeDefines.length; i++) {
    var d = new Date(Date.parse(popsSeries.timeDefines[i]));
    var key = dateKey(d);
    if (!blocks[key]) { blocks[key] = {}; order.push(key); }
    blocks[key][d.getHours()] = toInt(popArea.pops[i]);
  }
  var now = new Date();
  var nowKey = dateKey(now);
  var nowBlock = Math.floor(now.getHours() / 6) * 6;
  var popNow = -1, popNext = -1;
  if (blocks[nowKey] && blocks[nowKey][nowBlock] !== undefined) {
    popNow = blocks[nowKey][nowBlock];
  }
  var nextHour = nowBlock + 6;
  var nextKey = nowKey;
  if (nextHour >= 24) {
    nextHour = 0;
    nextKey = dateKey(new Date(now.getTime() + 24 * 60 * 60 * 1000));
  }
  if (blocks[nextKey] && blocks[nextKey][nextHour] !== undefined) {
    popNext = blocks[nextKey][nextHour];
  }
  var popTomorrow = -1;
  var tmKeyP = dateKey(new Date(now.getTime() + 24 * 60 * 60 * 1000));
  if (blocks[tmKeyP]) {
    for (var bh in blocks[tmKeyP]) {
      if (blocks[tmKeyP][bh] > popTomorrow) popTomorrow = blocks[tmKeyP][bh];
    }
  }
  var blockStrToday = '';
  var btDay = blocks[nowKey] || (order.length > 0 ? blocks[order[0]] : null);
  if (btDay) {
    var parts = [];
    var anyBlock = false;
    [0, 6, 12, 18].forEach(function (hh) {
      if (btDay[hh] !== undefined && btDay[hh] >= 0) { parts.push(String(btDay[hh])); anyBlock = true; }
      else parts.push('-');
    });
    if (anyBlock) blockStrToday = parts.join('/');
  }
  if (popNow < 0 && order.length > 0) {
    // Fall back to the first two blocks of the first day in the series.
    var first = blocks[order[0]];
    var keys = Object.keys(first).sort();
    if (keys.length > 0) popNow = first[keys[0]];
    if (keys.length > 1) popNext = first[keys[1]];
  }

  // Temperatures for the selected point
  var tempSeries = short.timeSeries[2];
  var tempArea = null;
  for (var j = 0; j < tempSeries.areas.length; j++) {
    if (tempSeries.areas[j].area.code === target[2]) tempArea = tempSeries.areas[j];
  }
  var maxToday = -999, minTomorrow = -999, maxTomorrow = -999;
  if (tempArea) {
    var tKey = dateKey(now);
    var tmKey = dateKey(new Date(now.getTime() + 24 * 60 * 60 * 1000));
    for (var k = 0; k < tempSeries.timeDefines.length; k++) {
      var td = new Date(Date.parse(tempSeries.timeDefines[k]));
      var tk = dateKey(td);
      var v = toInt(tempArea.temps[k]);
      if (tk === tKey && td.getHours() === 9) maxToday = v;
      if (tk === tmKey && td.getHours() === 0) minTomorrow = v;
      if (tk === tmKey && td.getHours() === 9) maxTomorrow = v;
    }
  }

  if (minTomorrow <= -999 && wMin[tmKey0] !== undefined && wMin[tmKey0] > -999) minTomorrow = wMin[tmKey0];
  if (maxTomorrow <= -999 && wMax[tmKey0] !== undefined && wMax[tmKey0] > -999) maxTomorrow = wMax[tmKey0];
  if (maxToday <= -999 && wMax[tKey0] !== undefined && wMax[tKey0] > -999) maxToday = wMax[tKey0];
  if (popTomorrow < 0 && wPops[tmKey0] !== undefined && wPops[tmKey0] >= 0) popTomorrow = wPops[tmKey0];

  // Today's minimum is shown only when the current forecast itself
  // carries it (the weekly series in the same fetched data); there is
  // no carry-over from yesterday's forecast. JMA normally leaves
  // today's weekly minimum blank, so it usually stays -999 and the
  // face shows "-". Today's maximum likewise comes only from the
  // current forecast above, so in the 17:00 edition (which no longer
  // contains today's temperatures) it also falls back to "-".
  var minToday = -999;
  if (wMin[tKey0] !== undefined && wMin[tKey0] > -999) minToday = wMin[tKey0];

  var payload = {
    'CODE_TODAY': codeToday,
    'CODE_TOMORROW': codeTomorrow,
    'MAX_TODAY': maxToday,
    'MIN_TODAY': minToday,
    'MIN_TOMORROW': minTomorrow,
    'MAX_TOMORROW': maxTomorrow,
    'BLOCKSTR_TMR': (function () {
      var bt = blocks[tmKeyP];
      if (bt) {
        var parts = [], any = false;
        [0, 6, 12, 18].forEach(function (hh) {
          if (bt[hh] !== undefined && bt[hh] >= 0) { parts.push(String(bt[hh])); any = true; }
          else parts.push('-');
        });
        if (any) return parts.join('/');
      }
      // Overnight (before the 05:00 edition) the short forecast has no
      // 6-hour blocks for tomorrow; fall back to the daily probability
      // so the line is never empty.
      return popTomorrow >= 0 ? String(popTomorrow) : '';
    })(),
    'BLOCKSTR': blockStrToday,
    'POP_NOW': popNow,
    'POP_NEXT': popNext,
    'POP_TOMORROW': popTomorrow,
    'CAT2_TODAY': cat2ForCode(codeToday),
    'CAT2_TOMORROW': cat2ForCode(codeTomorrow),
    'INVERT': settings.theme === 'invert' ? 1 : 0,
    'LOCSTR': target[5].toUpperCase(),
    'LOCSTR_JP': target[6],
    'AREASTR': areaStrEN(target),
    'AREASTR_JP': areaStrJP(target),
    'LANG': settings.lang === 'ja' ? 1 : 0,
    'CUR_TEMP': -999
  };
  fetchAmedasTemp(target[2], function(t) {
    if (t !== null) payload.CUR_TEMP = Math.round(t);
    Pebble.sendAppMessage(payload, function() {
      console.log('Weather sent: ' + target[5]);
    }, function(e) {
      console.log('Send failed: ' + JSON.stringify(e));
    });
  });
}

Pebble.addEventListener('ready', function() {
  console.log('JMA Weather face pkjs ready');
  refresh();
});

Pebble.addEventListener('appmessage', function(e) {
  if (e.payload && e.payload.REQUEST) refresh();
});

// ---------- Configuration page ----------
function regionOf(office) {
  var o = parseInt(office, 10);
  if (o < 20000) return '北海道';
  if (o < 80000) return '東北';
  if (o < 150000) return '関東';
  if (o < 240000) return '中部';
  if (o < 310000) return '近畿';
  if (o < 360000) return '中国';
  if (o < 400000) return '四国';
  if (o < 470000) return '九州';
  return '沖縄';
}

function configPage() {
  var options = '';
  var lastPref = '';
  for (var i = 0; i < POINTS.length; i++) {
    if (POINTS[i][8] !== lastPref) {
      if (lastPref) options += '</optgroup>';
      options += '<optgroup label="' + POINTS[i][8] + '">';
      lastPref = POINTS[i][8];
    }
    var sel = (POINTS[i][2] === settings.point) ? ' selected' : '';
    options += '<option value="' + POINTS[i][2] + '"' + sel + '>' +
               POINTS[i][7] + '（' + POINTS[i][6] + '）</option>';
  }
  if (lastPref) options += '</optgroup>';
  var gpsChecked = settings.mode === 'gps' ? ' checked' : '';
  var manChecked = settings.mode === 'manual' ? ' checked' : '';
  var enChecked = settings.lang === 'en' ? ' checked' : '';
  var jaChecked = settings.lang === 'ja' ? ' checked' : '';
  var normChecked = settings.theme !== 'invert' ? ' checked' : '';
  var invChecked = settings.theme === 'invert' ? ' checked' : '';
  return '<!DOCTYPE html><html><head><meta charset="utf-8">' +
    '<meta name="viewport" content="width=device-width, initial-scale=1">' +
    '<title>JMA Weather Settings</title>' +
    '<style>' +
    'body{font-family:sans-serif;margin:0;padding:16px;font-size:17px;' +
    'background:#ffffff;color:#111111}' +
    'h2{font-size:18px;background:#1565c0;color:#ffffff;' +
    'padding:10px 12px;border-radius:6px;margin:20px 0 10px}' +
    'h2:first-of-type{margin-top:0}' +
    'label{display:block;padding:12px;border:2px solid #999999;' +
    'border-radius:6px;margin:8px 0;background:#f5f5f5;color:#111111}' +
    'input[type=radio]{width:20px;height:20px;vertical-align:-3px;margin-right:8px}' +
    'select{font-size:17px;width:100%;padding:12px;margin:4px 0 8px;' +
    'background:#ffffff;color:#111111;border:2px solid #999999;border-radius:6px}' +
    'button{font-size:19px;font-weight:bold;width:100%;padding:16px;' +
    'margin-top:20px;background:#1565c0;color:#ffffff;border:none;border-radius:6px}' +
    '</style></head><body><h2>予報地点 / Location</h2>' +
    '<label><input type="radio" name="mode" value="gps"' + gpsChecked +
    '> GPS（現在地）</label>' +
    '<label><input type="radio" name="mode" value="manual"' + manChecked +
    '> 手動で選ぶ / Manual</label>' +
    '<select id="point">' + options + '</select>' +
    '<h2>表示言語 / Language</h2>' +
    '<label><input type="radio" name="lang" value="en"' + enChecked +
    '> English</label>' +
    '<label><input type="radio" name="lang" value="ja"' + jaChecked +
    '> 日本語</label>' +
    '<h2>表示テーマ / Theme</h2>' +
    '<label><input type="radio" name="theme" value="normal"' + normChecked +
    '> 通常（黒文字）/ Normal</label>' +
    '<label><input type="radio" name="theme" value="invert"' + invChecked +
    '> 反転（白文字）/ Inverted</label>' +
    '<button id="save">保存 / Save</button>' +
    '<script>' +

    'document.getElementById("save").addEventListener("click", function() {' +
    '  var mode = document.querySelector("input[name=mode]:checked").value;' +
    '  var lang = document.querySelector("input[name=lang]:checked").value;' +
    '  var point = document.getElementById("point").value;' +
    '  var theme = document.querySelector("input[name=theme]:checked").value;' +
    '  var result = { mode: mode, point: point, lang: lang, theme: theme };' +
    '  location.href = "pebblejs://close#" + encodeURIComponent(JSON.stringify(result));' +
    '});' +
    '</script></body></html>';
}

Pebble.addEventListener('showConfiguration', function() {
  Pebble.openURL('data:text/html;charset=utf-8,' + encodeURIComponent(configPage()));
});

Pebble.addEventListener('webviewclosed', function(e) {
  if (!e || !e.response || e.response === 'CANCELLED') return;
  try {
    var s = JSON.parse(decodeURIComponent(e.response));
    if (s.mode) settings.mode = s.mode;
    if (s.point) settings.point = s.point;
    if (s.lang) settings.lang = s.lang;
    if (s.theme) settings.theme = s.theme;
    saveSettings();
    refresh();
  } catch (err) {
    console.log('config parse error: ' + err);
  }
});
