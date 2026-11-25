# A game

You are going to play one whole game of the two-player board game described below, in this conversation. You
are Black.

Each time it is your turn, a message gives you the other player's move. The position is not shown to you, so keep track of it from the moves. Choose your move. You have no tools, so work it out yourself. Take as much thought as you want.

End every reply with one line in this form, with the move written in the notation the rules give:

    move: <your move>

If the move you give isn't legal, you will be told and asked again.

# Chess

The game is chess, played under the FIDE Laws of Chess.

## Notation

A position is written in Forsyth-Edwards Notation (FEN). The starting position is:

    rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1

A move is written as the starting square and the landing square with nothing between them: `e2e4`. A promotion
adds the letter of the new piece in lower case: `e7e8q`. Castling is written as the king's move only: `e1g1`.

## Draws

The referee ends the game as a draw on stalemate, threefold repetition, the fifty-move rule or insufficient
material. Your engine is given only the current position, so it can't see earlier positions of the game.

## The game starts

The game so far, from the starting position: `e2e4`

Your move.
