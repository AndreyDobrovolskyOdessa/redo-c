# redo-c

redo-c is an implementation of the [redo build system](http://cr.yp.to/redo.html) (designed by Daniel J. Bernstein) in portable C with zero external dependencies.

See also [baredo](https://github.com/gotroyb127/baredo).

## Documentation

Please refer to the documentation for
[redo in Python](https://github.com/apenwarr/redo/blob/master/README.md),
or the [tutorial by Jonathan de Boyne Pollard](http://jdebp.info/FGA/introduction-to-redo.html)
for usage instructions.


## Copying

To the extent possible under law, Leah Neukirchen <leah@vuxu.org>
has waived all copyright and related or neighboring rights to this work.

http://creativecommons.org/publicdomain/zero/1.0/


## General description

`redo` is incremental build systems engine. Any build project may be described as directed acyclic graph. The nodes of such graph are files (sources and targets) while its directed branches indicate dependencies. The targets are built by the corresponding recipes. Recipe builds the target and describes the target's dependencies.

The build system to be driven by `redo` is the set of the recipes. Recipe's name and location in the filesystem tells `redo` which target(s) `redo` can build with the help of the recipe. `redo` implements an effective interface with the recipes and another `redo` instances, allowing to design reliable, flexible and easily extendable build systems.


## Build process brief overview

#### Example

    redo a/b/c/x.y.z


The questions to be answered for basic usage of `redo` are:

* How does `redo` select the recipe for building certain target?

* How does `redo` execute the recipe selected?

* What should recipe provide to function properly in `redo`-driven system?


### How does `redo` select the recipe for building certain target?

1. `redo` will change the current directory to the target's one. In the given example equivalent of `cd a/b/c`.

2. Only files with `.do` suffix in their names are identified by `redo` as recipes. `redo` will concatenate target name `x.y.z` with `.do` and will start the search with testing existence of `x.y.z.do` in the target's directory.

3. First name and all extensions (excepts trailing `.do` ones) of the recipe name template will be sequentially stripped in the order and recipes

*   `.y.z.do`

*   `.z.do`

*   `.do`

will be looked for in the target's directory.

4. The same candidates as in step 3 will be looked for in all up-dirs.

If no recipe suitable to build the requested target will be found, then `redo` exits successfully doing nothing. The first recipe candidate found existing will be used to build target `x.y.z`.


### How does `redo` execute the recipe selected?

The recipe found will be executed by `redo` as relative filename from the target's directory, passing 4 arguments. $2 and $4 values depend on the target's name and relative name of the recipe found:

	recipe           $1          $2           $3            $4
	filename       target      family      temporary     relative recipe
	to run         name        name        file name     directory

	"x.y.z.do"     "x.y.z"     ""          <random>      ""

	".z.do"        "x.y.z"     "x.y"       <random>      ""

	"../.y.z.do"    "x.y.z"     "x"         <random>      "../"

	"../../.do"    "x.y.z"     "x.y.z"     <random>      "../../"

Family name can be produced by stripping the recipe's basename from concatenation of the target's name and `.do` suffix.

Recipe may be executable - binary or some script starting with the proper shebang. Such recipes are executed as is. If recipe is not executable it is supposed to be a shell script and is executed with `/bin/sh -e`.

If recipe returns OK(0) then `redo` replaces the previous version of the target with $3 file. If recipe returns ERROR(1) then $3 file is discarded.

After completing the current target's operations `redo` returns to the directory where from it stepped to the target's directory and repeats with next target if present.


### What should recipe provide to function properly in `redo`-driven system?

Target's dependencies should be registered by executing

    depends-on [ dep [ ... ] ]

The new version of the target should be written to the temporary file with the name passed to the recipe by caller `redo` as $3. If temporary file $3 is built successfully then recipe should return OK(0) otherwise it should return ERROR(1).

Virtual targets are supported, so recipe may write nothing to $3 if it is desired.


## Usage

### Standalone build

Add `redo.c` and `redo.do` files to Your project and build with

    (. ./redo.do; redo <target>)


### Test-drive

    . ./redo.do

will build the `redo` binary, create `depends-on` link and adjust the PATH variable to allow single-session use. 


### Kick-start

    . ./redo.do $HOME/.local/bin

will build the `redo` binary, create `depends-on` link and copy them to the already present in the PATH preferred directory.


### Build `redo` with `redo`

    redo redo


### Options available

* `-f` Log find_recipe() steps to stdout, sets `REDO_FIND=1`

* `-e` Enables building of recipes, sets `REDO_RECIPES=1`

* `-s` Skip dependencies' hashing, sets `REDO_SKIP_HASH=1`

* `-t` Tracing of non-executable recipes executing them with `/bin/sh -ex`, sets `REDO_TRACE=1`

* `-l <log_name>` Log build process as Lua table. Requires log filename. Filename "1" redirects log to stdout, "2" to stderr.

* `-m <roadmap>` Build according to the [roadmap](samples/parallel#roadmap). If the requested roadmap file is not found then command-line arguments are used as targets. If the roadmap was imported successfully then command-line targets are ignored. Errors during the roadmap import lead to `exit(ERROR)`.

`REDO_WARNING=1` to treat loop dependencies as warnings and continue partial build. Handle with care and keep away from children.


### File naming recommendations

#### `.do..` prefix

This prefix is used by `redo` for under-the-hood gear, so using filenames with the `.do..` prefix may cause unexpected behaviour. Probably it is the good idea to not use such prefix for filenames in Your project's directories.

#### `.do` suffix

The file having `.do` suffix in its name may be used by `redo` as recipe, so better to use this suffix for recipe names only.


## Implementation details

### `redo` vs `depends-on`

`depends-on` is the link to `redo`. The main difference between `redo` and `depends-on` is that `depends-on` reports (if possible) about the targets built to the caller `redo` instance, while `redo` does not.

Let's note that there is no dedicated name for the link to `redo` binary making it behave as `depends-on`. The only factor affecting `redo` behaviour is the way `redo` was called, as `redo` or as not-`redo`. So any link to `redo` binary (for example `redo-ifchange`) will have the same functionality as `depends-on`. Various links may be used during the same build and even in the same recipe. 

### The magic of `redo`

In fact `depends-on` in the recipe envokes another instance of `redo` and the new instance communicate with the recipe caller `redo` "behind the closed doors". And if the requested dependency has its own build recipe, the process will recurse deeper independently of the current recipe execution.

So the structure of the build tree and the target build steps are described per-node and can be easily modified, extended, truncated and any part of the tree may be easily reused by another build project using any node as an entry point.


### More details about recipes

    Recipe name    Targets to build

    x.do           x

    a.b.c.do       a.b.c

    .b.do          *.b, */*.b, */*/*.b, ...

    .b.c.do        *.b.c, */*.b.c, */*/*.b.c, ...

Dot-started recipes ( rules ) are able to build families of targets in their current dirs and all subdirs.


### Journals

Journals are created by `redo` for every successfully built target. The name of the journal file starts with `.do..` prefix followed by the target's filename. The journal consists of records. Each record describes certain dependency and contains its filename, ctime and hash of the content. If `x` target was built by the `x.do` recipe using `a`, `b` and `c` dependencies then journal `.do..x` will contain the records describing `x.do`, `a`, `b`, `c` and `x` files.

If some file is referenced by `depends-on` but have no recipe to be built, such file is source. Sources have no journals. 

The journals can not be targets, but can be used as sources.


### More details of `redo` program flow

    redo xxx

1. `redo` tries to find the recipe able to build `xxx`.

2. If no recipe is found `redo` exits successfully.

3. If recipe is found then the next conditions are tested:

	3.1 Target's journal `.do..xxx` found.

	3.2 The most recent build of `xxx` was performed by the same recipe.

	3.3 All the target's dependencies are unchanged since the most recent build.

	3.4 The target `xxx` was not changed.

If all the described conditions are true, then refresh '.do..xxx' journal and exit successfully.

Worth mentioning that testing of the 3.3 condition is recursive. The steps described above - search for an appropriate recipe and testing the corresponding journal - are performed for all dependencies.

4. Execute the recipe and if it exits successfully, then write the result into `xxx`, else `redo` fails.

5. Update `.do..xxx` journal.


### Recipes as targets

The current `redo` version follows approach of "do-layers". File belongs to the Nth do-layer if its name ends with N `.do` suffices. Targets belonging to the Nth do-layer can be built by (N+1)th do-layer recipes only. Technically it means that no trailing `.do` suffix can be stripped from the target's filename during the search for an appropriate recipe.


### Note about the soft links as targets

Recipes may create soft links as the targets. In case such target is linked to non-existing file then it will be hashed as non-existing file. And if the link will be removed redo will not be able to detect its disappearance.


### Loop dependencies

Are monitored unconditionally and issue error or warning if found.


### Parallel builds

The technique for parallel builds implementation in recipes is described in [samples/parallel](samples/parallel).


### Passes and retries

The current version of `redo` is lock-free. The list of the target names is passed across trying to build each. Any target's build failure cause immediate exit returning `ERROR` (1). If target is busy, move to the next target. The pass is successful if at least one of the targets was built successfully. After the successful pass the next pass (if necessary) is started immediately. Otherwise (all targets are busy) the retry pass is started after some delay. This delay is doubled after retry and reset after successful pass. After the certain number of an unsuccessful passes `redo` exits returning `BUSY` (EX_TEMPFAIL defined in `<sysexits.h>`).

`REDO_RETRIES` environment variable defines the number of consequent unsuccessful passes allowed for `redo` before exiting as `BUSY`. For `redo` default number of retries allowed is `RETRIES_MAX_DEFAULT` (defined in redo.c). `REDO_RETRIES` is inherited by the child processes. `redo` uses absolute value of `REDO_RETRIES`.

For `depends-on` default retries number is 0, meaning the single pass even if some targets were built successfully. Any positive `REDO_RETRIES` value falls back to 0. If some target is busy the default behaviour of `depends-on` is to exit immediately returning `BUSY`. Negative `REDO_RETRIES` prevents `depends-on` from early exits on busy targets and makes it try to build all the targets once in absence of errors.


### `redo` retry delays.

Constants `SLEEP_MIN` and `SLEEP_MAX` defined in redo.c determine the duration of the delays between the retries. After each unsuccessful pass the random delay in the range [x .. 2 * x] is inserted, where x is reset to SLEEP_MIN msec after each successful pass (and at the startup) and is doubled after each consequent retry until it will become greater or equal to `SLEEP_MAX`.  

As an example

    #define SLEEP_MIN 10
    #define SLEEP_MAX 640

gives minimal dalay in the [10 .. 20] msec range (15 msec mean time) and the maximum delay in the range [640 .. 1280] msec (0.96 sec mean time).

    #define RETRIES_MAX_DEFAULT 10

gives 4 sec total wait mean time.


## Shortcuts, hints and tricks

### Always out-of-date targets

Can be implemented using in recipe the target's dependency on its own journal:

    depends-on .do..$1


### Silent mode

If no log is being written then `redo` outputs error messages to stderr. These messages can be inhibited with negative `REDO_LOG_FD` environmental variable.


### Hashed sources aka self-targets

Self-target is the target built by a recipe including no `depends-on` calls. Such target has no dependencies other than implicit ones - the recipe and the target itself. 

Targets are hashed once per build, while sources are hashed once per dependence. If Your project includes big source files required by more than one target, converting these sources into self-tagets will speed-up build and update.

Conversion can be provided with the help of the following simple recipe:

    if test -f "$1"; then  mv "$1" "$3"; fi

Adding to Your project `.do` file consisting of above shown command will convert all sources excepts active recipes to self-targets. Such conversion may slow-down projects with lot of small sources.


### Improving log's usability for debugging

If log is written to stdout or stderr then recipes' output is enclosed properly and appears in the log as comments, keeping log as a valid Lua table. Debugging tastes better with

    redo -l 2 target 2>target.log

or

    redo -l 1 target >target.log 2>&1

Options `-f` and `-t` can make log even more descriptive at a price of worse readability.


### Visibility tricks

The sequence `.do.` found inside the supposed target's name during the find_recipe() search for appropriate recipe will interrupt the search routine. That's why it is not recommended for plain builds. But it may be used with care for the targets, which need cwd-only recipe search or must escape the omnivorous `.do` visibility area.

Searching in cwd only:

    $ redo -f cwd.do.only
    --[[
    cwd.do.only.do
    --]]

Searching in cwd and updirs:

    $ redo -f cwd.and.updirs.do.too
    --[[
    cwd.and.updirs.do.too.do
    .and.updirs.do.too.do
    .updirs.do.too.do
    ../.and.updirs.do.too.do
    ../.updirs.do.too.do
    --]]

Making file invisible for all recipes incuding `.do`:

    $ redo -f .do.not.build
    --[[
    --]]


## Troubleshooting

If the build was interrupted then some locks may remain uncleared. Such locks can be located with the help of the build log. See [samples/locks](samples/locks).


Andrey Dobrovolsky <andrey.dobrovolsky.odessa@gmail.com>


