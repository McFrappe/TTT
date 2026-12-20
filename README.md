![Tests](https://github.com/McFrappe/TTT/workflows/Tests/badge.svg)
![Formatted .c and .h files](https://github.com/McFrappe/TTT/workflows/Format/badge.svg)

# TTT
![TTT Normal View](images/ttt-normal.png)
TTT, Terminal Text TV, is a terminal version of the Swedish teletext system
("Text-TV") written in C, relying on the [Text TV API](https://texttv.nu/blogg/texttv-api).

## Text TV API
TTT gets each page from `https://api.texttv.nu/api/get/<page>`. The API sends
the page as HTML in the `content` field of the JSON response:

* Each line is a `<span class="line">` that holds one or more colored spans.
* Links are `<a href="/<page>">` tags.
* Graphic cells (for example the SVT logo) are spans with a GIF image from
  `https://l.texttv.nu/storage/chars/<id>.gif`. Each GIF is one teletext
  mosaic character with a 2x3 block pattern.

TTT downloads each glyph GIF one time per session, decodes it, and draws the
pattern as a Unicode sextant character.

### Terminal fonts
The sextant characters (U+1FB00 to U+1FB3B) need a terminal or font that
supports them, for example [Ghostty](https://ghostty.org). Apple Terminal does
not support them. When `TERM_PROGRAM` is `Apple_Terminal`, TTT uses 2x2
quadrant blocks instead.

## Dependencies
* [libcurl](https://curl.se/docs/install.html)
* [ncurses](https://invisible-island.net/ncurses)
* [CUnit](https://cunit.sourceforge.net) (only to run the tests)

`pkg-config` is optional. Without it, the build links with `-lcurl -lncurses`.

## Internal libraries
* [jsmn](https://github.com/zserge/jsmn) (included in the source)

## Installation
Install [libcurl](https://curl.se/docs/install.html) and [ncurses](https://invisible-island.net/ncurses)
if you do not already have them installed. These should be available in the repositories of your distribution - if not, refer to the links above.

### Official packages
Not yet available.

### Building from source
```
$ git clone https://github.com/McFrappe/TTT.git
$ cd TTT
$ sudo make install
```

The default installation path prefix is `/usr/local`, i.e. the program is
installed to `/usr/local/bin`. This can be changed by specifying another prefix:

```
$ sudo PREFIX="<your/prefix>" make install
```

## Usage
The program is launched with `ttt` (provided that the binary is included in your `$PATH`).

### Keybindings
All keybindings are listed in the help page of the program. This page can be
opened and closed using `?`.

### Commands
* `ttt update` - print the news titles from pages 101-102 that are new since
  the last run. The titles are saved in `$XDG_STATE_HOME/ttt/titles`
  (default `~/.local/state/ttt/titles`).

### Arguments
* `-h` - display help message
* `-r` - restore terminal colors on quit (using the `reset` syscall)
* `-d` - do not overwrite terminal colors (uses your terminal colors instead)
* `-t` - use transparent background for pages (instead of black)

#### Display

![TTT -d](images/ttt-d.png)![TTT -d -t](images/ttt-d-t.png)

## Development usage
```
$ make run        # run the program
$ make memrun     # run the program with valgrind

$ make test       # run tests
$ make memtest    # run tests with valgrind

$ make clean      # removes all compiled files
```
