# The languages

DS Medic follows the language of the console: French, German, Italian or Spanish, and English for all others. Settings >
Language in the app changes it. Reports, logs and everything that is sent stay in English, so that everybody can help
with them.

The translations were made with the help of AI. **If you speak one of these languages, corrections are very welcome.**
Each file here is a normal `.po` file, which a text editor or [Poedit](https://poedit.net/) opens.

| In a text | What it means |
| --- | --- |
| `%s`, `%d` | A name or a number is put in here. Keep all of them. `%2$s` is the second one: use the numbers when your language needs another order |
| `{1?day\|days}` | One word for exactly 1, another for all other numbers. The number in front says which `%d` it goes by |
| `\n` | A new line |

The screens are small: a line has 40 letters, a button less. `make lang` brings the files up to date with the code,
`python3 tools/lang.py check` says what is missing, wrong or too long, and `make sim-lang` shows every screen in every
language to a test that finds texts which do not fit. The pictures are then in `build/sim_fr` and so on.

If you do not want to build anything: [open an issue](https://github.com/snakeyfr/DSMedic/issues/new/choose) with the
text as it is and as it should be.

[`english.txt`](english.txt) lists what stays in English on purpose.
