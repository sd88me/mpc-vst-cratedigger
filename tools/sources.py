"""The SOURCES tab, what both looks share: the sources (their number is the `source` parameter's), what each one is and which settings it uses."""
N = 5
DISCOGS, CHANNEL, YOUTUBE, CRATE, LIBRARY = range(N)
KEYS = [("DISCOGS", "source_discogs"), ("YOUTUBE", "source_youtube"), ("CHANNEL", "source_channel"), ("LIBRARY", "source_library"), ("MY CRATE", "source_crate")]   # ONLINE x 3, YOURS x 2
INFO = {
    DISCOGS: ("RECORDS LISTED ON DISCOGS", "USES THE FILTERS TAB AND TEXT"),
    YOUTUBE: ("A YOUTUBE SEARCH", "USES TEXT, LENGTH AND MUSIC ONLY"),
    CHANNEL: ("ONE YOUTUBE CHANNEL", "USES THE CHANNEL, TEXT AND LENGTH"),
    LIBRARY: ("YOUR OWN MUSIC FILES", "USES THE FILTERS TAB, TEXT AND LENGTH"),
    CRATE: ("RECORDS YOU STARRED", "USES TEXT"),
}
USED = {"length": (YOUTUBE, CHANNEL, LIBRARY), "youtube": (YOUTUBE,), "channel": (CHANNEL,)}   # the groups with a lamp
FILTERS = (DISCOGS, LIBRARY)          # the ones that dig with the FILTERS tab
NO_COUNTRY = (LIBRARY,)               # ... but a file has no country


def when(T, src):
    """Shown while this source is picked."""
    return ["IndexedEnabling/%d/%d/%s" % (src, N, T.P("source"))]
