const gridEl = document.getElementById("grid");
const statusEl = document.getElementById("status");
const diffEl = document.getElementById("difficulty");
const timerEl = document.getElementById("timer");
const lbDiffEl = document.getElementById("lb-diff");
const scoreForm = document.getElementById("score-form");
const playerInput = document.getElementById("player-name");
const scoreBody = document.getElementById("score-body");

let puzzle = [];
let token = "";
let cells = [];
let startMs = 0;
let elapsedSec = 0;
let timerId = null;
let finished = false;
let solvedByAuto = false;
let reqSeq = 0;

function formatTime(sec) {
  const m = String(Math.floor(sec / 60)).padStart(2, "0");
  const s = String(sec % 60).padStart(2, "0");
  return `${m}:${s}`;
}

function startTimer() {
  clearInterval(timerId);
  startMs = Date.now();
  elapsedSec = 0;
  timerEl.textContent = "00:00";
  timerId = setInterval(() => {
    elapsedSec = Math.floor((Date.now() - startMs) / 1000);
    timerEl.textContent = formatTime(elapsedSec);
  }, 500);
}

function stopTimer() {
  clearInterval(timerId);
  elapsedSec = Math.max(1, Math.floor((Date.now() - startMs) / 1000));
  timerEl.textContent = formatTime(elapsedSec);
}

function setStatus(text, kind = "") {
  statusEl.textContent = text;
  statusEl.className = "status" + (kind ? ` ${kind}` : "");
}

function readBoard() {
  return Array.from({ length: 9 }, (_, r) =>
    Array.from({ length: 9 }, (_, c) => {
      const val = parseInt(cells[r][c].value, 10);
      return Number.isInteger(val) && val >= 1 && val <= 9 ? val : 0;
    })
  );
}

function clearHighlights() {
  for (let r = 0; r < 9; r++) {
    for (let c = 0; c < 9; c++) {
      cells[r][c].classList.remove("conflict", "hint");
    }
  }
}

function renderGrid(grid) {
  gridEl.innerHTML = "";
  cells = Array.from({ length: 9 }, () => Array(9));
  for (let r = 0; r < 9; r++) {
    for (let c = 0; c < 9; c++) {
      const input = document.createElement("input");
      input.type = "text";
      input.inputMode = "numeric";
      input.maxLength = 1;
      input.className = "cell";
      if (c === 2 || c === 5) input.classList.add("box-right");
      if (r === 2 || r === 5) input.classList.add("box-bottom");
      if (grid[r][c] !== 0) {
        input.value = String(grid[r][c]);
        input.readOnly = true;
        input.classList.add("given");
      } else {
        input.addEventListener("input", () => {
          input.value = input.value.replace(/[^1-9]/g, "");
          input.classList.remove("conflict", "hint");
        });
      }
      gridEl.appendChild(input);
      cells[r][c] = input;
    }
  }
}

async function api(url, method = "GET", body = null) {
  const opts = { method, headers: {} };
  if (body !== null) {
    opts.headers["Content-Type"] = "application/json";
    opts.body = JSON.stringify(body);
  }
  const res = await fetch(url, opts);
  const ct = res.headers.get("content-type") || "";
  const data = ct.includes("application/json") ? await res.json() : {};
  if (!res.ok) throw new Error(data.error || `HTTP ${res.status}`);
  return data;
}

function escapeHtml(text) {
  return String(text).replace(/[&<>"']/g, (ch) => ({
    "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;"
  }[ch]));
}

async function loadScores() {
  const diff = diffEl.value;
  lbDiffEl.textContent = diff;
  const data = await api(`/api/scores?difficulty=${encodeURIComponent(diff)}`);
  if (!data.scores.length) {
    scoreBody.innerHTML = '<tr><td colspan="3" class="empty">No scores yet.</td></tr>';
    return;
  }
  scoreBody.innerHTML = data.scores
    .map((s, i) => `<tr><td>${i + 1}</td><td>${escapeHtml(s.player)}</td><td>${formatTime(s.seconds)}</td></tr>`)
    .join("");
}

async function newGame() {
  const seq = ++reqSeq;
  finished = false;
  solvedByAuto = false;
  scoreForm.classList.add("hidden");
  setStatus("Generating puzzle...");
  try {
    const data = await api("/api/new", "POST", { difficulty: diffEl.value });
    if (seq !== reqSeq) return;
    puzzle = data.puzzle;
    token = data.token;
    renderGrid(puzzle);
    startTimer();
    setStatus(`New ${data.difficulty} puzzle loaded (${data.clues} clues).`);
    await loadScores();
  } catch (err) {
    if (seq === reqSeq) setStatus(err.message, "err");
  }
}

async function checkGame() {
  if (!cells.length) return;
  clearHighlights();
  try {
    const data = await api("/api/check", "POST", { puzzle, board: readBoard() });
    if (data.conflicts.length) {
      for (const [r, c] of data.conflicts) cells[r][c].classList.add("conflict");
      setStatus(`Found ${data.conflicts.length} conflicting cell(s).`, "err");
      return;
    }
    if (data.solved) {
      if (!finished) {
        finished = true;
        stopTimer();
      }
      setStatus(`Solved in ${formatTime(elapsedSec)}!`, "ok");
      if (!solvedByAuto) scoreForm.classList.remove("hidden");
      return;
    }
    setStatus("No conflicts so far. Keep going!", "ok");
  } catch (err) {
    setStatus(err.message, "err");
  }
}

async function hintMove() {
  if (!cells.length || finished) return;
  clearHighlights();
  try {
    const data = await api("/api/hint", "POST", { puzzle, board: readBoard() });
    if (data.done) {
      await checkGame();
      return;
    }
    const cell = cells[data.row][data.col];
    cell.value = String(data.value);
    cell.classList.add("hint");
    setStatus(`Hint placed ${data.value} at row ${data.row + 1}, col ${data.col + 1}.`, "ok");
  } catch (err) {
    setStatus(err.message, "err");
  }
}

async function solveGame() {
  if (!cells.length) return;
  clearHighlights();
  try {
    const data = await api("/api/solve", "POST", { puzzle });
    for (let r = 0; r < 9; r++) {
      for (let c = 0; c < 9; c++) {
        if (puzzle[r][c] === 0) cells[r][c].value = String(data.solution[r][c]);
      }
    }
    finished = true;
    solvedByAuto = true;
    stopTimer();
    scoreForm.classList.add("hidden");
    setStatus("Board solved by server backtracking solver.", "ok");
  } catch (err) {
    setStatus(err.message, "err");
  }
}

function clearInputs() {
  if (!cells.length) return;
  clearHighlights();
  for (let r = 0; r < 9; r++) {
    for (let c = 0; c < 9; c++) {
      if (puzzle[r][c] === 0) cells[r][c].value = "";
    }
  }
  finished = false;
  solvedByAuto = false;
  scoreForm.classList.add("hidden");
  startTimer();
  setStatus("Player entries cleared.");
}

scoreForm.addEventListener("submit", async (e) => {
  e.preventDefault();
  const player = playerInput.value.trim();
  if (!player) return;
  try {
    const res = await api("/api/scores", "POST", {
      player,
      difficulty: diffEl.value,
      token,
      puzzle,
      board: readBoard()
    });
    scoreForm.classList.add("hidden");
    playerInput.value = "";
    const secs = res.saved.seconds;
    timerEl.textContent = formatTime(secs);
    setStatus(`Score saved for ${player} (${formatTime(secs)}).`, "ok");
    await loadScores();
  } catch (err) {
    setStatus(err.message, "err");
  }
});

document.getElementById("btn-new").addEventListener("click", newGame);
document.getElementById("btn-check").addEventListener("click", checkGame);
document.getElementById("btn-hint").addEventListener("click", hintMove);
document.getElementById("btn-solve").addEventListener("click", solveGame);
document.getElementById("btn-clear").addEventListener("click", clearInputs);
diffEl.addEventListener("change", newGame);

newGame();
