# libfold

A C11 library for offline search across writing systems.

<p align="center">
  <img src="docs/images/names.svg" width="860" alt="Search spellings include 坂本龍一 as sakamotoryuichi, 王菲 as wangfei, Björk as bjork, 서울 as seoul, بيروت as beirut, मुंबई as mumbai, Шостакович as shostakovich, เชียงใหม่ as chiangmai and თბილისი as tbilisi.">
</p>

Ignoring accents lets a search for `bjork` find Björk. It still misses
王菲 when someone types `wangfei`.

libfold turns UTF-8 text into spellings you can index alongside the original.
For word search, `fold_tokens` gives you a graph of the words and their
spellings, each linked to its place in the original. A search for `fei`
can find 王菲 and highlight just 菲.

The reading tables are built in. The library runs on native platforms and
WebAssembly without third-party dependencies.

## Install

On Linux, use GNU Make and a C11 compiler such as GCC or Clang.

```sh
make          # Build the library and command-line tool
make install  # Install the library, header and links files under ~/.local
```

Set `PREFIX` to install elsewhere. The pkg-config package is `fold`.
For a freestanding wasm32 archive, run `make wasm` with Clang and llvm-ar.

## See the readings

```sh
printf '%s\n' '東京' | build/fold-cli --segments | tr '\037' '\n'
```

<p align="center">
  <img src="docs/images/readings.svg" width="720" alt="東京 folds to 东京, with alternate readings dongjing, toukyou and tokyo.">
</p>

The primary fold comes first, followed by [alternate readings](HISTORY.md#why-readings-stay-separate).
Index them separately so a match can't start in one spelling and end in another.

Run `build/fold-cli --conventions latin-german,pt --explain` and type Müller
to see which convention produced each spelling. German adds `mueller`.
Selecting Portuguese (`pt`) includes `miller`, a spelling someone might type
by ear.

## Find a name in C

```c
#include <stdio.h>
#include <string.h>

#include <fold.h>

int main(void) {
    const char name[] = "坂本龍一";
    fold_all_result readings = {0};
    if (fold_all(NULL, NULL, name, sizeof name - 1, NULL, &readings) != FOLD_OK) {
        return 1;
    }

    for (size_t i = 0; i < readings.count; i++) {
        if (strstr(readings.items[i].text, "sakamoto")) {
            puts(name);
            break;
        }
    }
    fold_all_free(NULL, &readings);
    return 0;
}
```

Save as `example.c` and compile with
`cc -std=c11 -Iinclude example.c build/libfold.a -o example`.
`./example` prints 坂本龍一 once, even though several readings match.

Only `FOLD_OK` means the call succeeded. A successful call can still leave
out readings. Before saving an index, check the result's `complete` flag.

## Compare names across languages

Two spellings of a name can have no letters in common. Give both with their
languages to see whether they are likely the same name and which parts
belong together:

```sh
build/fold-cli --match people ru 'Дмитрий Шостакович' en 'Shostakovich Dmitri'
```

```text
match: score 1426, review above 240, match above 692
  Дмитрий = Dmitri  +548  Д>D м>m и>i т>t р>r ий>i
  Шостакович = Shostakovich  +986  Ш>Sh о>o с>s т>t а>a к>k о>o в>v и>i ч>ch
```

The answer is `match`, `review` or `no match`. Names in between go to review,
for a person to decide. The comparison needs a links file, which comes with
libfold for 23 languages. [Matching names](docs/matching.md) shows how to do
this in C and what the answers can't tell.

## Reference

See [fold.h](include/fold.h) for the C API and `build/fold-cli --help` for CLI options.
libfold is a pre-release. Until 1.0, a minor version such as 0.5 can change
the C interface, and its release notes say what to update. Patch versions
such as 0.4.1 never do.

Read [Indexing text](docs/search.md) for phrase search and highlighting, or
[Editing the language data](docs/editing.md) to change a reading.

The [match test](tools/matchbench/README.md) measures how well names match across
languages, beside AnyAscii, ICU and others.

## License

The code is under the [Unlicense](UNLICENSE), and so are the
[links files](data/LINKS.md#the-files). The default build includes attributed
Unihan and rare Han data under [separate terms](data/tables/han/NOTICE).

`make install FOLD_DATA_PROFILE=unlicense-core` omits those tables. Both
profiles use Unicode data for normalization and character classes and ship
the [Unicode data license](data/unihan/UNICODE-LICENSE.txt).
