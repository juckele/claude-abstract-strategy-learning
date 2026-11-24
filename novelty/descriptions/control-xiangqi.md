# Hive and Brook

Hive and Brook is a game for two players, Amber and Moss. Each commands a colony of bees and tries to trap the
other colony's Queen.

## Board and setup

The pieces stand on the points where lines cross, not inside the squares. The board is a grid of 9 vertical
lines (files 1 to 9, counted from Amber's left) and 10 horizontal lines (ranks 1 to 10, counted from Amber's
side). That gives 90 points.

Between rank 5 and rank 6 runs the **brook**. Ranks 1 to 5 are Amber's bank; ranks 6 to 10 are Moss's bank.
Pieces that may cross the brook step straight over it from rank 5 to rank 6 or back as a normal one-point move.

Each player has a **hive**: the 3×3 block of points on files 4 to 6 of their three nearest ranks (ranks 1 to 3
for Amber, ranks 8 to 10 for Moss).

Each player has 16 bees: one Queen, two Nurses, two Drones, two Hoppers, two Haulers, two Slingers and five
Workers.

Amber's setup:

- Rank 1, files 1 to 9: Hauler, Hopper, Drone, Nurse, Queen, Nurse, Drone, Hopper, Hauler.
- Rank 3: Slingers on files 2 and 8.
- Rank 4: Workers on files 1, 3, 5, 7 and 9.

Moss's setup mirrors it: the same row on rank 10, Slingers on rank 8 (files 2 and 8), Workers on rank 7.

## Turns

Amber moves first, and the players then take turns. A turn is one move of one of your bees. A bee may not move
onto a point held by its own colony. If it moves onto a point held by an enemy bee, that bee is removed.

- **Queen:** one point along a line (forward, back, left or right). She may never leave her hive.
- **Nurse:** one point diagonally. She may never leave the hive.
- **Drone:** exactly two points diagonally. He can't jump: if the point in the middle is occupied, the move is
  blocked. He may never cross the brook.
- **Hopper:** one point along a line and then one point diagonally outward, ending two files and one rank (or
  two ranks and one file) from where it started. It can't jump: if the first point along the line is occupied,
  that move is blocked.
- **Hauler:** any number of points along a line, without passing over another bee.
- **Slinger:** when it doesn't capture, it moves like a Hauler. To capture, it moves along a line and must jump
  over exactly one bee (of either colony) that stands somewhere between it and the enemy bee it captures.
- **Worker:** one point straight forward. Once it has crossed the brook, it may also move one point to the left
  or right. It never moves backward and does not change on reaching the far rank.

## Threats and the end of the game

A Queen is **threatened** when an enemy bee could capture her on the next move. You may never make a move that
leaves your own Queen threatened.

The two Queens may never face each other along the same file with no bee between them. A move that would leave
them like that is illegal.

A player who has no legal move loses, whether or not their Queen is threatened at that moment.

A player may not threaten the enemy Queen forever with the same repeated moves, or chase one enemy bee forever;
the player who is forcing the repetition must change their move. If neither player can make progress, the game
is a draw.
