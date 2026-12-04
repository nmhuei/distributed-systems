import random

CLUES = {"easy": 40, "medium": 32, "hard": 26}
MAX_SOLVE_STEPS = 50000


def is_valid_grid(grid):
    return (
        isinstance(grid, list)
        and len(grid) == 9
        and all(
            isinstance(row, list)
            and len(row) == 9
            and all(isinstance(v, int) and not isinstance(v, bool) and 0 <= v <= 9 for v in row)
            for row in grid
        )
    )


def candidates(board, r, c):
    used = set(board[r]) | {board[i][c] for i in range(9)}
    br, bc = (r // 3) * 3, (c // 3) * 3
    for i in range(br, br + 3):
        for j in range(bc, bc + 3):
            used.add(board[i][j])
    return [d for d in range(1, 10) if d not in used]


def select_mrv_cell(board):
    best = None
    best_cands = None
    for r in range(9):
        for c in range(9):
            if board[r][c] == 0:
                cands = candidates(board, r, c)
                if not cands:
                    return (r, c), []
                if best_cands is None or len(cands) < len(best_cands):
                    best = (r, c)
                    best_cands = cands
                    if len(cands) == 1:
                        return best, best_cands
    return best, best_cands


def solve_in_place(board, randomize=False, budget=None):
    if budget is not None:
        if budget[0] <= 0:
            return False
        budget[0] -= 1
    cell, cands = select_mrv_cell(board)
    if cell is None:
        return True
    if not cands:
        return False
    if randomize:
        random.shuffle(cands)
    r, c = cell
    for d in cands:
        board[r][c] = d
        if solve_in_place(board, randomize, budget):
            return True
    board[r][c] = 0
    return False


def solve(board):
    if find_conflicts(board):
        return None
    copy = [row[:] for row in board]
    return copy if solve_in_place(copy, randomize=False, budget=[MAX_SOLVE_STEPS]) else None


def count_solutions(board, limit=2):
    cell, cands = select_mrv_cell(board)
    if cell is None:
        return 1
    if not cands:
        return 0
    r, c = cell
    total = 0
    for d in cands:
        board[r][c] = d
        total += count_solutions(board, limit - total)
        if total >= limit:
            board[r][c] = 0
            return total
    board[r][c] = 0
    return total


def generate(difficulty="medium"):
    target = CLUES.get(difficulty, CLUES["medium"])
    board = [[0] * 9 for _ in range(9)]
    for box in range(0, 9, 3):
        digits = list(range(1, 10))
        random.shuffle(digits)
        for idx, d in enumerate(digits):
            board[box + idx // 3][box + idx % 3] = d
    solve_in_place(board, randomize=True)
    solution = [row[:] for row in board]
    puzzle = [row[:] for row in board]
    cells = [(r, c) for r in range(9) for c in range(9)]
    random.shuffle(cells)
    clues = 81
    for r, c in cells:
        if clues <= target:
            break
        backup = puzzle[r][c]
        puzzle[r][c] = 0
        if count_solutions([row[:] for row in puzzle], limit=2) == 1:
            clues -= 1
        else:
            puzzle[r][c] = backup
    return puzzle, solution, clues


def find_conflicts(board):
    bad = set()
    for i in range(9):
        row_seen = {}
        col_seen = {}
        for j in range(9):
            rv = board[i][j]
            if rv:
                if rv in row_seen:
                    bad.add((i, j))
                    bad.add((i, row_seen[rv]))
                else:
                    row_seen[rv] = j
            cv = board[j][i]
            if cv:
                if cv in col_seen:
                    bad.add((j, i))
                    bad.add((col_seen[cv], i))
                else:
                    col_seen[cv] = j
    for br in range(0, 9, 3):
        for bc in range(0, 9, 3):
            seen = {}
            for r in range(br, br + 3):
                for c in range(bc, bc + 3):
                    v = board[r][c]
                    if v:
                        if v in seen:
                            bad.add((r, c))
                            bad.add(seen[v])
                        else:
                            seen[v] = (r, c)
    return sorted([r, c] for r, c in bad)


def check_board(puzzle, board):
    for r in range(9):
        for c in range(9):
            if puzzle[r][c] != 0 and board[r][c] != puzzle[r][c]:
                return {"valid": False, "solved": False, "conflicts": [[r, c]], "error": "given cell modified"}
    conflicts = find_conflicts(board)
    filled = all(board[r][c] != 0 for r in range(9) for c in range(9))
    return {"valid": len(conflicts) == 0, "solved": filled and len(conflicts) == 0, "conflicts": conflicts}


def get_hint(puzzle, board):
    solution = solve(puzzle)
    if solution is None:
        return None
    for r in range(9):
        for c in range(9):
            if board[r][c] == 0:
                return {"row": r, "col": c, "value": solution[r][c]}
    for r in range(9):
        for c in range(9):
            if board[r][c] != solution[r][c]:
                return {"row": r, "col": c, "value": solution[r][c]}
    return {"done": True}
