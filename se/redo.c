/* An implementation of the redo build system
   in portable C with zero dependencies

   http://cr.yp.to/redo.html
   https://jdebp.info/FGA/introduction-to-redo.html
   https://github.com/apenwarr/redo/blob/master/README.md
   http://news.dieweltistgarnichtso.net/bin/redo-sh.html

   To the extent possible under law,
   Leah Neukirchen <leah@vuxu.org>
   has waived all copyright and related or neighboring rights to this work.

   http://creativecommons.org/publicdomain/zero/1.0/
*/


/***********************************************************

This redo-c version can be found at:

	https://github.com/AndreyDobrovolskyOdessa/redo-c

which is the fork of:

	https://github.com/leahneukirchen/redo-c

This is minimal version of redo-c-fest. Hashing is skipped,
log is not available, loop dependencies cause the build to
be always BUSY, roadmaps are not supported.


Andrey Dobrovolsky <andrey.dobrovolsky.odessa@gmail.com>

***********************************************************/


#define _GNU_SOURCE 1

#include <sys/param.h>
#include <sys/stat.h>
#include <sys/wait.h>

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sysexits.h>
#include <unistd.h>
#include <time.h>


/********************* Globals *************************/

static int	eflag;


#define HASH_LEN	32
#define HEXHASH_LEN	(HASH_LEN * 2)
#define HEXDATE_LEN	16

#define DATE_OFFSET	(HEXHASH_LEN + 1)
#define NAME_OFFSET	(DATE_OFFSET + HEXDATE_LEN + 1)

#define RECORD_SIZE	(NAME_OFFSET + PATH_MAX + 1)

static char	record_buf[RECORD_SIZE],
		build_date[HEXDATE_LEN + 1];

#define hexhash (record_buf)
#define hexdate (record_buf + DATE_OFFSET)
#define namebuf (record_buf + NAME_OFFSET)


/**************** Literals *****************/

static const char

	recipe_suffix[]  = ".do",

	journal_prefix[] = ".do..",
	draft_prefix[]	 = ".do...do..",
	tmp_prefix[]	 = ".do...do...do..",

	dirup[] = "../",

	no_hash[HEXHASH_LEN + 1] =

"================================================================";


static void
msg(const char *x, const char *y)
{
	dprintf(2, "%s : %s\n", x, y);
}


static char *
get_dep_full(char *dep_full, const char *dep, size_t dep_len)
{
	dep_full = getcwd(dep_full, PATH_MAX - dep_len - 2);

	if (dep_full) {
		char *ptr = strchr(dep_full, 0);

		*ptr++ = '/';
		strcpy(ptr, dep);
	}

	return dep_full;
}


/*************** Basic routines ********************************/

static const char *
base_name(const char *path)
{
	char *slash = strrchr(path, '/');

	return slash ? slash + 1 : path;
}


static int
setenvint(const char *name, int i)
{
	char buf[32];

	snprintf(buf, sizeof buf, "%d", i);

	return setenv(name, buf, 1);
}


#define stringize(s) stringyze(s)
#define stringyze(s) #s

static void
print_time(uint64_t t)
{
	snprintf(hexdate, HEXDATE_LEN+1, "%0"stringize(HEXDATE_LEN) PRIx64, t);
}


static void
datefile(const char *name, struct stat *st)
{
	print_time(stat(name, st) ? 0 : st->st_ctime);
}


static char *
file_chdir(int *fd, char *name)
{
	int fd_new;
	char *slash = strrchr(name, '/');


	if (!slash)
		return name;

	*slash = 0;
	fd_new = openat(*fd, name, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	*slash = '/';

	if (fd_new < 0)
		perror("openat dir");
	else if (fchdir(fd_new) < 0)
		perror("chdir");
	else {
		*fd = fd_new;
		return slash + 1;
	}

	return 0;
}


/************************* Engine gears **************************************/

#define SUFFIX_LEN	(sizeof recipe_suffix - 1)

#define reserve(space)	if (recipe_free < (space)) return 0;\
			recipe_free -= (space)

static char *
find_recipe(char *dep, char *recipe_rel, size_t recipe_free, const char *slash)
{
	char	*recipe = recipe_rel,
		*end  = strchr(dep, 0),
		*tail = end,
		*ext, *shadow;

	size_t recipe_size = (end - dep) + sizeof recipe_suffix;


	/* rewind .do tail inside dependency name */

	while (1) {
		ext = tail - SUFFIX_LEN;
		if ((ext < dep) || strncmp(ext, recipe_suffix, SUFFIX_LEN))
			break;

		/* if we are still here means the dep is a recipe */

		if (!eflag)
			return 0;

		tail = ext;
	}

	shadow = strstr(dep, ".do.");
	if (shadow == tail)
		shadow = 0;

	reserve(recipe_size);		/* initial recipe name size */
	strcpy(end, recipe_suffix);

/*
	The full dependency name is used for recipe search only in the
	current directory. The search in the updirs omits the first name.
	Omitting increases the free space for recipe_rel and is done only
	once, that's why it can be done preliminarily.
*/
	ext = strchr(dep, '.');
	recipe_free += ext - dep;


	for ( ; slash ; slash = strchr(slash + 1, '/')) {

		while (dep != shadow) {
			strcpy(recipe, dep);

			if (access(recipe_rel, F_OK) == 0) {
				*dep = '\0';
				return recipe;
			}

			if (dep == tail)
				break;

			while (*++dep != '.');
		}

		dep = ext;		/* omit the first name */

		reserve(sizeof dirup - 1);
		recipe = stpcpy(recipe, dirup);
	}

	return 0;
}


enum errors {
	OK	= 0,
	ERROR	= 1,
	BUSY	= EX_TEMPFAIL
};

#define ERRORS 0xff


enum hints {
	IS_SOURCE	= 0x100,
	RECENT		= 0x200
};

#define HINTS (~ERRORS)


static int
choose(const char *old, const char *new, int err)
{
	struct stat st;

	if (err)
	{
		if ((lstat(new, &st) == 0) && remove(new)) {
			perror("remove new");
			err = ERROR;
		}
	}
		else
	{
		if ((lstat(old, &st) == 0) && remove(old)) {
			perror("remove old");
			err = ERROR;
		}

		if ((lstat(new, &st) == 0) && rename(new, old)) {
			perror("rename");
			err = ERROR;
		}
	}

	return err;
}


#define NAME_MAX 255

static int
run_recipe(int fd, const char *recipe_rel, const char *target,
				const char *family, size_t reldir_len)
{
	int err = ERROR;

	pid_t pid;

	char	reldir[PATH_MAX],
		tmp[NAME_MAX + 1];


	memcpy(reldir, recipe_rel, reldir_len);
	reldir[reldir_len] = '\0';

	strcpy(stpcpy(tmp, tmp_prefix), target);

	pid = fork();
	if (pid < 0)
		perror("fork");
	else if (pid == 0) {

		if (setenvint("REDO_FD", fd)) {
			perror("setenv");
			exit(-1);
		}

		if (access(recipe_rel, X_OK) != 0) /* executable? */
			execl("/bin/sh", "/bin/sh", "-e", recipe_rel,
				target, family, tmp, reldir, (char *)0);
		else
			execl(recipe_rel, recipe_rel,
				target, family, tmp, reldir, (char *)0);

		perror("execl");
		exit(-1);
	} else {
		if (wait(&err) < 0)
			perror("wait");
		else {
			if (WIFEXITED(err))
				err = WEXITSTATUS(err);
			else if (WIFSIGNALED(err)) {
				err = WTERMSIG(err);
				dprintf(2, "Terminated.\n");
			}
		}
	}

	return choose(target, tmp, err);
}


static int
read_record(char *buf, FILE *f, const char *filename)
{
	if(fgets(buf, RECORD_SIZE, f)) {
		char *eol_ch = strchr(buf, '\n');

		if (eol_ch && ((eol_ch - buf) >= NAME_OFFSET)) {
			*eol_ch = '\0';
			return 1;
		}

		msg("Warning! Truncated record found", filename);
	}

	return 0;
}


#define may_need_rehash(hint) ((hint & IS_SOURCE) || !(hint & RECENT))

static int
dep_changed(const char *record, int hint)
{
	const char	*filename = record + NAME_OFFSET,
			*filedate = record + DATE_OFFSET;

	struct stat st;
	int missing = may_need_rehash(hint);


	if (missing)
		datefile(filename, &st);

	if (strncmp(filedate, hexdate, HEXDATE_LEN) == 0) {
/*
		Dependency date matching its journal record date means
		that dependency was not modified and the hash from its
		journal record can be forwarded to the global buffer
		to be used by write_dep().
*/
		memcpy(hexhash, record, HEXHASH_LEN);
		return 0;
	}

	if (missing)
		memcpy(hexhash, no_hash, HEXHASH_LEN);

	return strncmp(record, hexhash, HEXHASH_LEN) ||
		(strncmp(record, no_hash, HEXHASH_LEN) == 0);
}


static int
write_dep(int fd, const char *dep, int hint)
{
	if (may_need_rehash(hint)) {
		struct stat st;

		memcpy(hexhash, no_hash, HEXHASH_LEN);
		datefile(dep, &st);
	}

	hexhash[HEXHASH_LEN] = '\0';
	hexdate[HEXDATE_LEN] = '\0';

	if (dprintf(fd, "%s %s %s\n", hexhash, hexdate, dep) < 0) {
		perror("dprintf");
		return ERROR;
	}

	return OK;
}



#define fail() err && (err != BUSY)

#define CR_WR_TR (O_CREAT | O_WRONLY | O_TRUNC)

static int update_dep(int dir_fd, char *dep_path, int *hint);

static int
do_update_dep(int dir_fd, const char *dep, char *dep_full)
{
	char	*recipe,
		recipe_rel[PATH_MAX],
		journal[NAME_MAX + 1],
		draft  [NAME_MAX + 1],
		family [NAME_MAX + 1],
		*mark = "...";

	int	draft_fd, err = OK, up_to_date = 0, hint, new_recipe = 1;

	struct stat st;

	FILE *journal_f;


	strcpy(family, dep);
	recipe = find_recipe(family, recipe_rel, sizeof recipe_rel, dep_full);

	if (!recipe)
		return IS_SOURCE;


	strcpy(stpcpy(journal, journal_prefix), dep);
	datefile(journal, &st);

	if (strcmp(hexdate, build_date) >= 0)
		return (st.st_mode & S_IRUSR) ? OK : ERROR;


	strcpy(stpcpy(draft, draft_prefix), dep);
	draft_fd = open(draft, O_CREAT | O_WRONLY | O_EXCL, 0666);

	if (draft_fd < 0) {
		if (errno == EEXIST)
			return BUSY;
		perror("open exclusive");
		return ERROR;
	}


	journal_f = fopen(journal, "r");

	if (journal_f) {
		char record[RECORD_SIZE];
		char *filename = record + NAME_OFFSET;

		while (read_record(record, journal_f, journal)) {
			int self = !strcmp(filename, dep);

			hint = IS_SOURCE;

			if ((new_recipe &&
				(new_recipe = strcmp(filename, recipe_rel))) ||
			    (!self &&
				(err = update_dep(dir_fd, filename, &hint))) ||
			    dep_changed(record, hint) ||
			    (err = write_dep(draft_fd, filename,
							RECENT)) ||
			    (self && (up_to_date = 1)))
								break;
		}

		fclose(journal_f);
		hint = 0;
	}

	if (new_recipe)
		err = update_dep(dir_fd, recipe_rel, &hint);

	if (!err && !up_to_date) {
		lseek(draft_fd, 0, SEEK_SET);

		(void)(
			(err = write_dep(draft_fd, recipe_rel, hint)) ||
			(err = run_recipe(draft_fd, recipe_rel, dep,
					family, recipe - recipe_rel)) ||
			(err = write_dep(draft_fd, dep, IS_SOURCE))
		);

		if (fail()) {
			if (journal_f)
				chmod(journal, st.st_mode & (~S_IRUSR));
			else
				close(open(journal, CR_WR_TR, 0222));
		}

		mark = "->";
	}

	if (fail())
		dprintf(2, "redo %s\n     %s %s %d\n",
				dep_full, recipe_rel, mark, err);

	close(draft_fd);

	return choose(journal, draft, err) | RECENT;
}


#define TRACK_DELIM ':'

static int
update_dep(int dir_fd, char *dep_path, int *hint)
{
	int	dep_dir_fd = dir_fd,
		err = ERROR;


	if (strchr(dep_path, TRACK_DELIM))
		msg("Illegal symbol "stringize(TRACK_DELIM), dep_path);
	else {
		char 	*dep = file_chdir(&dep_dir_fd, dep_path),
			dep_full[PATH_MAX];

		if (!dep)
			msg("Missing dependency directory", dep_path);
		else {
			size_t	dep_len = strlen(dep);

			if (dep_len > (NAME_MAX + 1 - sizeof tmp_prefix))
				msg("Dependency name too long", dep);
			else if (!get_dep_full(dep_full, dep, dep_len))
				msg("Failed to get cwd", dep_path);
			else
				err = do_update_dep(dep_dir_fd, dep, dep_full);
		}

		if (dir_fd != dep_dir_fd) {
			if (fchdir(dir_fd) < 0) {
				perror("chdir back");
				err = ERROR;
			}
			close(dep_dir_fd);
		}
	}

	*hint = err & HINTS;

	return err & ERRORS;
}


/***************** main() helpers ****************************/

static int
envint(const char *name)
{
	char *var = getenv(name);

	return var ? strtol(var, 0, 10) : 0;
}


static int
keepdir()
{
	int fd = open(".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);

	if (fd < 0) {
		perror("dir open");
		exit(-1);
	}

	return fd;
}


static void
date_build(const char *name)
{
	const char *var = getenv(name);

	if (var)
		memcpy(build_date, var, HEXDATE_LEN);
	else {
		FILE *f = tmpfile();
		struct stat st;

		print_time(fstat(fileno(f), &st) ? 0 : st.st_ctime);
		setenv(name, strcpy(build_date, hexdate), 1);
		fclose(f);
	}
}


#define SLEEP_MIN	10
#define SLEEP_MAX	640

#define MS_PER_S	1000
#define NS_PER_MS	1000000

static void
hurry_up_on(int startup_or_success)
{
	static int night;

	if (startup_or_success)
		night = SLEEP_MIN;
	else {
		int asleep = night + (rand() % night); /* ms */
		struct timespec s, r;

		if (night < SLEEP_MAX)
			night *= 2;

		s.tv_sec  =  asleep / MS_PER_S;
		s.tv_nsec = (asleep % MS_PER_S) * NS_PER_MS;

		nanosleep(&s, &r);
	}
}


#define HELP "redo-c-se\n\n\
Usage: redo [-se] [TARGET [...]]\n\
       depends-on [-se] [DEP [...]]\n\n\
       -s   skip hashing (always on, provides compatibility)\n\
       -e   enable recipes' builds, sets REDO_RECIPES=1\n\n\
       REDO_RETRIES - parallel builds tuning\n\n"


#define RETRIES_MAX_DEF	10

int
main(int argc, char *argv[])
{
	int	opt, fd = -1, dir_fd = keepdir(),
		done, i, hint, retries_max, retries, err = OK;


	opterr = 0;

	while ((opt = getopt(argc, argv, "+se")) != -1) {
		switch (opt) {
		case 's':
			break;
		case 'e':
			setenvint("REDO_RECIPES", 1);
			break;
		default:
			dprintf(2, HELP);
			return ERROR;
		}
	}


	eflag = envint("REDO_RECIPES");
	date_build("REDO_BUILD_DATE");
	retries_max = envint("REDO_RETRIES");

	if (strcmp(base_name(argv[0]), "redo")) {
		if (retries_max > 0)
			retries_max = 0;
		fd = envint("REDO_FD");
	} else
		retries_max = retries_max ? abs(retries_max) : RETRIES_MAX_DEF;


	argc -= optind;
	argv += optind;
	done = 0;

	srand(getpid());
	retries = retries_max;

	do {
		hurry_up_on(retries-- == retries_max);

		for (i = 0; i < argc; i++) {
			if (argv[i]) {
				err = update_dep(dir_fd, argv[i], &hint);
				if ((err == OK) && (fd > 0))
					err = write_dep(fd, argv[i], hint);

				if (err == OK) {
					argv[i] = 0;
					done++;
					retries = retries_max;
				} else if (err != BUSY) {
					err = ERROR;
					break;
				} else if (retries_max == 0)
					break;
			}
		}
	} while ((err != ERROR) && (done < argc) && (retries > 0));

	if (err != ERROR)
		err = (done < argc) ? BUSY : OK;

	return err;
}

