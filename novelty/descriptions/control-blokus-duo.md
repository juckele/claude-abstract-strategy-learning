# Patchwork Feud

Patchwork Feud is a game for two players, Plum and Saffron. They take turns sewing patches of their own colour
onto a quilt, and each tries to use up more of their fabric than the other.

## Board and setup

The quilt is a grid of 14×14 squares, with columns and rows numbered 1 to 14 from one corner.

Each player has the same set of 21 patches. A patch is made of 1 to 5 unit squares joined edge to edge, and the
set contains every possible such shape exactly once, where two shapes that differ only by turning or flipping
count as the same shape:

- 1 patch of one square
- 1 patch of two squares
- 2 patches of three squares
- 5 patches of four squares
- 12 patches of five squares

That is 89 unit squares per player. A patch may be turned and flipped any way before it is sewn on.

## Turns

Plum goes first, and the players then take turns sewing one patch onto the quilt. A patch must lie entirely on
the quilt, on empty squares, lined up with the grid. Patches never move once sewn.

- Your first patch must cover your starting square. Plum's starting square is column 5, row 5. Saffron's is
  column 10, row 10.
- Every later patch must touch at least one of your own patches corner to corner, and must not share any edge
  with one of your own patches.
- Your patches may touch the other player's patches in any way, corners or edges.

If you can't sew any of your remaining patches, you pass, and you are out for the rest of the game. The other
player carries on alone for as long as they can.

## End of the game and scoring

The game ends when neither player can sew a patch.

Each player loses 1 point for every unit square in the patches they still hold. A player who sewed all 21
patches gains 15 points, and 5 more if the last patch they sewed was the one-square patch. The higher score
wins.
