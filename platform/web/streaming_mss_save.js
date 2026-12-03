// (kompoz::media_smoothstreaming, before dash.js's Smooth Streaming plugin: dash.mss.min.js puts its
// MssHandler on the dashjs it finds, then overwrites the global with its own export; kept here, put
// back by streaming_mss_restore.js)
globalThis.kompozDashjs = globalThis.dashjs;
