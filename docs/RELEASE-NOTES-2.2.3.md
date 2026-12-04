# Crate Digger 2.2.3

**Discogs search now needs your own free Discogs token.** Discogs refuses requests without authentication (issue #40).

- **Put the token in the plugin folder.** Save it as `discogs_token.txt`, next to `plugin.json`, and press SEARCH again: no restart
  and no config file under `/data`. Get a token at <https://www.discogs.com/settings/developers>. The installer keeps the file on upgrades.
- **A clear message.** Without a token the screen says `DISCOGS NEEDS A TOKEN, SEE THE README`. Before, it said the token was rejected.
- **Upgrades keep your look.** The installer no longer drops the DECK LOOK choice (`cratedigger-skin.txt`).
- **Already using a token? Nothing to do.** A token set up for 2.2.2 or earlier is copied into `discogs_token.txt` by the first
  Discogs search. From then on that file is the one to edit.
- YouTube and channel search need no token.

Tested with a real Discogs token. MPC Live III (MPC OS 3.10.1): upgrade from 2.2.1 with a token set the old way; it was copied into
`discogs_token.txt`, the look and channel list were kept, and search and playback worked. Akai Force (MPC OS 3.10.1), on an earlier
2.2.3 build: the message without a token, a search right after adding `discogs_token.txt`, playback, and the token kept on reinstall.
