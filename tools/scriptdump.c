// scriptdump: prints the dialogue script and titles the port reads from the player's program.
// Usage: scriptdump GAME     (package file or folder). The profile name shows as {NAME}.
#include "../src/pkg.h"
#include "../src/script.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put(int g, int c, const char *field, const char *v)
{
	if (!v) return;
	printf("%d %d %s=", g, c, field);
	for (const char *p = v; *p; p++) {
		if (*p == SCRIPT_NAME_MARK[0]) fputs("{NAME}", stdout);
		else putchar(*p);
	}
	putchar('\n');
}

int main(int argc, char **argv)
{
	if (argc < 2) { fprintf(stderr, "usage: scriptdump GAME\n"); return 2; }
	char err[160] = "";
	Pkg *pkg = pkg_open(argv[1], err, sizeof err);
	if (!pkg) { fprintf(stderr, "%s: %s\n", argv[1], err); return 1; }
	size_t n;
	uint8_t *exe = pkg_read(pkg, "584E07D1/Don't Be Nervous Talking To Girls.exe", &n);
	if (!exe) { fprintf(stderr, "program not found in the game\n"); return 1; }
	Script s;
	if (script_load(exe, n, &s, err, sizeof err)) { fprintf(stderr, "script: %s\n", err); return 1; }
	for (int g = 0; g < SCRIPT_GIRLS; g++)
		for (int c = 0; c < s.clip_count[g]; c++) {
			ScriptClip *k = &s.clip[g][c];
			put(g, c, "Talk", k->talk);
			put(g, c, "Option_A", k->option_a);
			put(g, c, "Option_B", k->option_b);
			printf("%d %d Response_A=%d\n%d %d Response_B=%d\n", g, c, k->response_a, g, c, k->response_b);
			put(g, c, "Minigame_Question", k->mg_question);
			put(g, c, "Minigame_Answer_A", k->mg_a);
			put(g, c, "Minigame_Answer_B", k->mg_b);
			put(g, c, "Minigame_Answer_X", k->mg_x);
			put(g, c, "Minigame_Answer_Y", k->mg_y);
		}
	for (int g = 0; g < SCRIPT_GIRLS; g++) printf("count %d %d\n", g, s.clip_count[g]);
	for (int i = 0; i < s.title_count; i++) printf("title %d %s\n", i, s.title[i]);
	script_free(&s);
	free(exe);
	pkg_close(pkg);
	return 0;
}
