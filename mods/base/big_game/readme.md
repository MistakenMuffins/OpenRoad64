# The Big Game's settings

Change these files with any text editor. They are read again whenever the main menu opens from the first screen.
What is wrong or missing is named in the log, and the usual value is used instead.

`level_1.json`, `level_2.json` and so on: one file for each level. Another one with the next number is one more level.

| In a level | |
|---|---|
| `busted_fine`, `repair_cost` | What it costs to be caught, or to wreck the bike |
| `weapon` | What the player gets on reaching the level, by the kind of bike |
| `shop` | The bikes for this level, with the `price`. `rider`, from 1 to 20, is who comes with it until the player picks another one |
| `races` | As many as you like, in their order |

| In a race | |
|---|---|
| `name` | What the race is called in the menu |
| `track` | Which track it is on. No track twice in one level |
| `money` | The prizes: first place, second place and so on. Winning again pays a half, then a third... |
| `riders` | How many each gang has, with the player in `own_gang`: also `rival_gang`, `own_gang_2`, `rival_gang_2`, `own_solo` and `rival_solo` |
| `police` | How many `riders` there are at once, and how often they come: `per_km` |
| `vehicles_per_km`, `people_per_km` | How much traffic, and how many people on foot |

`game.json` has what counts for the whole game. The bikes in `last_shop` are for sale on the last level. The combat bonus is multiplied
by the level. The opponents' skill, from 0 to 1, grows from `first` to `last` with each race of the level that is done.
