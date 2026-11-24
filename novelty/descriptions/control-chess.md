# Tidecourt

Tidecourt is a game for two players, Pearl and Ink, on a reef of 8×8 cells. Each player commands a shoal of sea
creatures and tries to trap the other player's Leviathan.

## Board and setup

The reef has 8 columns, numbered 1 to 8 from Pearl's left, and 8 rows, numbered 1 to 8 from Pearl's side. The
cells alternate between light sand and dark sand, and the cell in column 1, row 1 is dark.

Each player has 16 creatures: one Leviathan, one Siren, two Barges, two Eels, two Crabs and eight Minnows.

Pearl's row 1, from column 1 to column 8: Barge, Crab, Eel, Siren, Leviathan, Eel, Crab, Barge. Pearl's eight
Minnows fill row 2. Ink's creatures mirror them: row 8 holds Barge, Crab, Eel, Siren, Leviathan, Eel, Crab,
Barge from column 1 to column 8, and Ink's Minnows fill row 7.

## Turns

Pearl moves first, and the players then take turns. A turn is one move of one of your creatures. A creature may
not move onto a cell held by a creature of its own shoal. If it moves onto a cell held by an enemy creature,
that creature is eaten and removed from the game.

- **Barge:** any number of cells along a row or a column, without passing over another creature.
- **Eel:** any number of cells along a diagonal, without passing over another creature.
- **Siren:** any number of cells along a row, a column or a diagonal, without passing over another creature.
- **Crab:** two cells along a row or column and then one cell to the side, in one leap. It jumps over anything
  in between.
- **Leviathan:** one cell in any of the eight directions.
- **Minnow:** one cell straight forward (towards the enemy's side) onto an empty cell. From its starting row it
  may instead go two cells straight forward, if both cells are empty. A Minnow never eats straight ahead: it
  eats by moving one cell diagonally forward onto an enemy creature, and it may move diagonally only to eat.

Three special moves:

- **Wake bite.** When a Minnow has just made the two-cell move and lands beside an enemy Minnow on the same row,
  that enemy Minnow may, on the very next turn only, move diagonally forward onto the cell that was skipped and
  eat the Minnow that skipped it.
- **Growing up.** A Minnow that reaches the furthest row is replaced at once by a Siren, Barge, Eel or Crab of
  the same shoal, as its owner chooses.
- **Sheltering.** Once per game a player may move the Leviathan two cells along its home row towards one of its
  Barges, and put that Barge on the cell the Leviathan passed over. This is allowed only if neither of the two
  has moved yet in the game, every cell between them is empty, the Leviathan is not snared, and the Leviathan
  does not pass over or land on a cell where an enemy creature could eat it.

## Snares and the end of the game

A Leviathan is **snared** when an enemy creature could eat it on the next move. You may never make a move that
leaves your own Leviathan snared.

- If your Leviathan is snared and you have no legal move, you lose.
- If your Leviathan is not snared and you have no legal move, the game is a draw.
- The game is also a draw if the same position, with the same player to move and the same moves available,
  occurs for the third time; if fifty turns by each player pass with no creature eaten and no Minnow moved; or
  if neither player has enough creatures left to ever trap a Leviathan.
