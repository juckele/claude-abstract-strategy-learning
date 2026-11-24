# Lanternfield

Lanternfield is a game for two players, Slate and Chalk. They take turns hanging lanterns on a field of posts,
and the player who ends up holding more of the field wins.

## Board and setup

The field is a grid of 19 by 19 posts, joined to their neighbours by ropes along the rows and columns. Each post
has up to four neighbours (left, right, up, down); posts on the edge have three and corner posts have two.
Diagonals don't count for anything.

The field starts empty. Each player has as many lanterns of their colour as they need.

## Turns

Slate goes first, and the players then take turns. On your turn you either hang one lantern of your colour on
an empty post, or pass. Lanterns never move once hung.

Lanterns of one colour that are joined to each other through neighbouring posts form a **cluster**. A single
lantern with no same-coloured neighbour is a cluster of one. A cluster's **air** is the set of empty posts
neighbouring any of its lanterns.

After you hang a lantern:

1. Every enemy cluster that now has no air is taken down and removed from the field.
2. Then, if the cluster containing your new lantern has no air, the move was illegal: you may not hang a lantern
   where it would be left without air, unless hanging it takes down at least one enemy cluster first.

You may not hang a lantern that would make the whole field look exactly as it did after your own previous turn.

## End of the game and scoring

The game ends when both players pass one after the other.

Each player scores one point for every lantern they have on the field, plus one point for every empty post in a
region of empty posts that touches only their colour. An empty region that touches both colours scores for
nobody. Chalk, who went second, adds 7.5 points. The higher score wins, so there are no draws.
