// (kompoz::media_smoothstreaming, after dash.js's Smooth Streaming plugin: dash.js itself put back,
// its MssHandler on it, where dash.js's MediaPlayer looks for it)
if (globalThis.kompozDashjs) globalThis.dashjs = globalThis.kompozDashjs;
delete globalThis.kompozDashjs;
