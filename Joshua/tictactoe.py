#!/usr/bin/env python3

import time
import sys
import tty, termios
import fcntl
import os

BLANK = ' '
class TTT_board():
    def __init__(self):
        # create empty board
        #self.board = [[' ',' ',' '],
        #         [' ',' ',' '],
        #         [' ',' ',' ']]
        self.board = [[BLANK,BLANK,BLANK],
                 [BLANK,BLANK,BLANK],
                 [BLANK,BLANK,BLANK]]
        self.markCount = 0

    def print(self,marksonly = True):
        for ridx,row in enumerate(self.board):
            for cidx,col in enumerate(row):
                print(col,end='')
                if cidx < len(row)-1:
                    if marksonly:
                        right()
                    else:
                        print('|',end='')
            print()
            if ridx < len(self.board)-1:
                if marksonly:
                    traverse(1,0)
                else:
                    print("-----")
        print()

    def setmark(self,pos,mark):
        self.board[pos[0]][pos[1]] = mark
        self.markCount += 1

    def iswinner(self):
        ''' determines if there is a winner, and returns
        (False, None, None) if there isn't a winner yet.
        If there is a winner, returns (True, mark, ((,),(,),(,)))
        where mark is 'X' or 'O' and ((,),(,),(,)) is
        a tuple of (r,c) positions for the three winning
        squares. Only a single win is reported, and if both
        players have 'won', one of them will be declared a winner'''

        # horz 
        for ridx,r in enumerate(self.board):
            if BLANK in r: continue # rows with blanks can't be winners
            if r.count(r[0]) == len(r):
                # winner!
                return (True, r[0], ((ridx,0),(ridx,1),(ridx,2)))

        # vert 
        for cidx in range(len(self.board[0])):
            col = [r[cidx] for r in self.board]
            if BLANK in col: continue # columns with blanks can't be winners
            if col.count(col[0]) == len(col):
                # winner!
                return (True, col[0], ((0,cidx),(1,cidx),(2,cidx)))

        # diag
        # top left to bottom right
        tl_to_br = [self.board[0][0],self.board[1][1],self.board[2][2]]
        # bottom left to top right
        bl_to_tr = [self.board[0][2],self.board[1][1],self.board[2][0]]
        for diag in [tl_to_br,bl_to_tr]:
            if BLANK in diag: continue
            if diag.count(diag[0]) == len(diag):
                # winner!
                if diag == tl_to_br:
                    return (True, diag[0], ((0,0),(1,1),(2,2)))
                else:
                    return (True, diag[0], ((0,2),(1,1),(2,0))) 
        # no winner :(
        return (False, None, None)
    def othermark(self,mark):
        return 'X' if mark == 'O' else 'O'

ESCAPE = chr(0x1b)
def clear():
    print("{}[2J{}[H".format(ESCAPE,ESCAPE),end='')

def up():
    print("{}[1A".format(ESCAPE),end='')

def down():
    print("{}[1B".format(ESCAPE),end='')

def right():
    print("{}[1C".format(ESCAPE),end='')

def left():
    print("{}[1D".format(ESCAPE),end='')
    
def saveCoords():
    print("{}7".format(ESCAPE),end='')

def restoreCoords():
    print("{}8".format(ESCAPE),end='')

def traverse(vert,horz):
    '''moves the cursor vert by horz, where up is negative, and left is negative'''
    for i in range(abs(vert)):
        if vert > 0:
            down()
        else:
            up()
    for i in range(abs(horz)):
        if horz > 0:
            right()
        else:
            left()

def print_debug(s):
    return # comment for debugging
    saveCoords()
    print(s+"                        ")
    restoreCoords()

def drawBoard():
    print(" | | ")
    print("-----")
    print(" | | ")
    print("-----")
    print(" | | ")

def getch_with_sleep():
  fd = sys.stdin.fileno()

  oldterm = termios.tcgetattr(fd)
  newattr = termios.tcgetattr(fd)
  newattr[3] = newattr[3] & ~termios.ICANON & ~termios.ECHO
  termios.tcsetattr(fd, termios.TCSANOW, newattr)

  oldflags = fcntl.fcntl(fd, fcntl.F_GETFL)
  fcntl.fcntl(fd, fcntl.F_SETFL, oldflags | os.O_NONBLOCK)

  try:        
    while 1:            
      try:
        time.sleep(1)
        c = sys.stdin.read(1)
        break
      except IOError: pass
  finally:
    termios.tcsetattr(fd, termios.TCSAFLUSH, oldterm)
    fcntl.fcntl(fd, fcntl.F_SETFL, oldflags)
  return c

def walkBoard(board,mark):
    '''cursor should be on the bottom left, below the board'''
    while True:
        traverse(-6,0)
        for r in range(3):
            for c in range(3):
                if (board.board[r][c] != BLANK): 
                    print(board.board[r][c],end='')
                    right()
                    continue # skip marked spaces
                print('?',end='')
                left()
                sys.stdout.flush()
                #time.sleep(1)
                ch = getch_with_sleep()
                if ch == ' ':
                    board.setmark((r,c),mark)
                    print(mark,end='')
                    #traverse(5-(r*2),-c*2-1)
                    # move back to top
                    traverse(-r*2,-c*2-1)
                    return (r,c)
                else:
                    print(" ",end='')
                right()
            traverse(2,-6)

def block_or_win_pos(board,mark):
    #horz
    for ridx, r in enumerate(board.board):
        if BLANK in r and r.count(mark) == 2:
            return(ridx,r.index(BLANK))
    #vert
    for cidx in range(len(board.board[0])):
        col = [r[cidx] for r in board.board]
        if BLANK in col and col.count(mark) == 2:
            print_debug("vert")
            return (col.index(BLANK),cidx)
    #diag
    # top left to bottom right
    tl_to_br = [board.board[0][0],board.board[1][1],board.board[2][2]]
    # bottom left to top right
    bl_to_tr = [board.board[0][2],board.board[1][1],board.board[2][0]]
    for diag in [tl_to_br,bl_to_tr]:
        if BLANK in diag and diag.count(mark) == 2:
            pos = diag.index(BLANK)
            if diag == tl_to_br:
                print_debug("diag")
                return (pos,pos)
            else:
                print_debug("diag2")
                if pos == 0:
                    return (0,2)
                elif pos == 1:
                    return (1,1)
                else:
                    return (2,0)
    
    print_debug("none")
    return None

def playMove(board,mark):
    ''' The basic AI works like this:
    1. If the center square is open, mark it.
    2. If the only mark is in the center, take the
       top left corner (could be any corner)
    3. For all other moves, if we can win, win
    4. If we need to block, then block.
    5. If you don't need to block, make a move that will win
       or put you in the position to win.
    '''
    # 1. If the center square is open, mark it
    if board.board[1][1] == BLANK:
        board.setmark((1,1),mark)
        print_debug("pos 1")
        return
    
    # 2. If the only mark is in the center, take the top left corner
    if board.markCount == 1 and board.board[1][1] != BLANK:
        board.setmark((0,0),mark)
        print_debug("pos 2")
        return

    # 3. If we can win, win
    winpos = block_or_win_pos(board,mark)
    if winpos:
        board.setmark(winpos,mark)
        print_debug("pos 3")
        return

    # 4. If we need to block, we must
    blockpos = block_or_win_pos(board,board.othermark(mark))
    if blockpos:
        print_debug("pos 4")
        board.setmark(blockpos,mark)
        return

    # 5. Always go in a corner, if possible 
    if board.board[0][0] == BLANK:
        board.setmark((0,0),mark)
        print_debug("pos 5a")
        return
    elif board.board[0][2] == BLANK:
        board.setmark((0,2),mark)
        print_debug("pos 5b")
        return
    elif board.board[2][0] == BLANK:
        board.setmark((2,0),mark)
        print_debug("pos 5c")
        return
    elif board.board[2][2] == BLANK:
        board.setmark((2,2),mark)
        print_debug("pos 5d")
        return
    else:
        # 6. Go in any blank at this point
        for ridx, r in enumerate(board.board):
            for cidx, c in enumerate(r):
                if board.board[ridx][cidx] == BLANK:
                    board.setmark((ridx,cidx),mark)
                    print_debug("pos 6")
                    return
    print_debug("no position!")

def real_player_turn(board,mark):
    xpos = walkBoard(board,mark)
    board.print()

def ai_player_turn(board, mark):
    playMove(board, mark)
    traverse(-6,0)
    board.print()

def check_for_winner(board):
    winner = board.iswinner()
    if winner[0]:
        print("{} wins!".format(winner[1]))
        #print(winner)
        quit()
    elif board.markCount == 9:
        print("Tie game!")
        quit()

if __name__ == "__main__":
    clear()
    board = TTT_board()
    print("You are playing X. Press the space bar when the cursor is over the square you want to mark.")
    board.print(marksonly=False)
    while True:
        real_player_turn(board,'X')
        check_for_winner(board)
        ai_player_turn(board,'O')
        check_for_winner(board)

