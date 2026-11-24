## Notation

A cell is written as its column digit and then its row digit: `52` is column 5, row 2.

A move is written as the starting cell, a hyphen and the landing cell: `52-54`. The same form is used whether
or not the move eats a creature.

- **Growing up:** add `=` and the letter of the new creature: `57-58=S`.
- **Sheltering:** write the Leviathan's move only: `51-71` or `51-31`.
- **Wake bite:** write the Minnow's move only: `55-66`.

A position is written as five fields separated by spaces:

1. The eight rows from row 8 down to row 1, separated by `/`. Each row is eight characters, for columns 1 to 8.
   `.` is an empty cell. Pearl's creatures are capital letters and Ink's are lower case: `L` Leviathan, `S`
   Siren, `B` Barge, `E` Eel, `C` Crab, `M` Minnow.
2. The side to move: `P` for Pearl or `I` for Ink.
3. Which sheltering moves are still possible because neither creature has moved: `A` for Pearl with the Barge
   that started in column 1, `H` for Pearl with the Barge that started in column 8, `a` and `h` the same for
   Ink. Written in the order `AHah`, or `-` if there are none.
4. The cell a Minnow skipped with a two-cell move on the previous turn, or `-`.
5. The number of turns, counting both players, since a creature was last eaten or a Minnow last moved.

The starting position is:

    bceslecb/mmmmmmmm/......../......../......../......../MMMMMMMM/BCESLECB P AHah - 0

A position can also be drawn as a board, with row 8 at the top and the same characters:

    8  b c e s l e c b
    7  m m m m m m m m
    6  . . . . . . . .
    5  . . . . . . . .
    4  . . . . . . . .
    3  . . . . . . . .
    2  M M M M M M M M
    1  B C E S L E C B
       1 2 3 4 5 6 7 8
