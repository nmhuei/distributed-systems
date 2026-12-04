import hashlib
import hmac
import json
import os
import time
from flask import Flask, jsonify, render_template, request
from store import ScoreStore, StoreError
from sudoku import CLUES, check_board, generate, get_hint, is_valid_grid, solve

app = Flask(__name__)
store = ScoreStore()
SECRET = os.environ.get("SUDOKU_SECRET", "local-dev-secret").encode()


def json_body():
    data = request.get_json(silent=True)
    return data if isinstance(data, dict) else {}


def sign_puzzle(puzzle, difficulty, issued_at):
    payload = json.dumps({"p": puzzle, "d": difficulty, "t": issued_at}, separators=(",", ":")).encode()
    sig = hmac.new(SECRET, payload, hashlib.sha256).hexdigest()
    return f"{issued_at}.{sig}"


def verify_token(token, puzzle, difficulty):
    if not isinstance(token, str) or "." not in token:
        return None
    ts_str, sig = token.split(".", 1)
    if not ts_str.isdigit():
        return None
    issued_at = int(ts_str)
    expected = sign_puzzle(puzzle, difficulty, issued_at).split(".", 1)[1]
    if not hmac.compare_digest(sig, expected):
        return None
    elapsed = max(1, int(time.time()) - issued_at)
    return elapsed if elapsed <= 86400 else None


@app.errorhandler(StoreError)
def handle_store_error(err):
    return jsonify({"error": str(err)}), 503


@app.get("/")
def index():
    return render_template("index.html", backend=store.backend)


@app.get("/health")
def health():
    return jsonify({"status": "ok", "backend": store.backend})


@app.post("/api/new")
def api_new():
    data = json_body()
    diff = data.get("difficulty", "medium")
    if diff not in CLUES:
        return jsonify({"error": "invalid difficulty"}), 400
    puzzle, _, clues = generate(diff)
    token = sign_puzzle(puzzle, diff, int(time.time()))
    return jsonify({"difficulty": diff, "puzzle": puzzle, "clues": clues, "token": token})


@app.post("/api/check")
def api_check():
    data = json_body()
    puzzle, board = data.get("puzzle"), data.get("board")
    if not is_valid_grid(puzzle) or not is_valid_grid(board):
        return jsonify({"error": "invalid board"}), 400
    return jsonify(check_board(puzzle, board))


@app.post("/api/hint")
def api_hint():
    data = json_body()
    puzzle, board = data.get("puzzle"), data.get("board")
    if not is_valid_grid(puzzle) or not is_valid_grid(board):
        return jsonify({"error": "invalid board"}), 400
    hint = get_hint(puzzle, board)
    if hint is None:
        return jsonify({"error": "unsolvable puzzle"}), 400
    return jsonify(hint)


@app.post("/api/solve")
def api_solve():
    data = json_body()
    puzzle = data.get("puzzle")
    if not is_valid_grid(puzzle):
        return jsonify({"error": "invalid puzzle"}), 400
    solution = solve(puzzle)
    if solution is None:
        return jsonify({"error": "unsolvable puzzle"}), 400
    return jsonify({"solution": solution})


@app.get("/api/scores")
def api_get_scores():
    diff = request.args.get("difficulty")
    if diff and diff not in CLUES:
        return jsonify({"error": "invalid difficulty"}), 400
    return jsonify({"backend": store.backend, "scores": store.top_scores(diff)})


@app.post("/api/scores")
def api_post_score():
    data = json_body()
    raw_player = data.get("player")
    player = raw_player.strip()[:24] if isinstance(raw_player, str) else ""
    diff = data.get("difficulty")
    puzzle, board = data.get("puzzle"), data.get("board")
    if not player or diff not in CLUES:
        return jsonify({"error": "invalid player or difficulty"}), 400
    if not is_valid_grid(puzzle) or not is_valid_grid(board):
        return jsonify({"error": "invalid board"}), 400
    seconds = verify_token(data.get("token"), puzzle, diff)
    if seconds is None:
        return jsonify({"error": "invalid puzzle token"}), 400
    if not check_board(puzzle, board)["solved"]:
        return jsonify({"error": "board is not solved"}), 400
    entry = store.add_score(player, diff, seconds)
    return jsonify({"saved": entry, "backend": store.backend}), 201


if __name__ == "__main__":
    app.run(host="127.0.0.1", port=int(os.environ.get("PORT", 8080)))
