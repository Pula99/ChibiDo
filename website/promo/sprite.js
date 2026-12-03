// Renders one frame of a ChibiDo sprite sheet (4 cols x 5 rows of 128px cells).
// Rows: 0 idle, 1 draw/greet, 2 action, 3 victory, 4 walk.
function sprite(sheet, col, row, size, flip) {
  const s = size / 128;
  const d = document.createElement("div");
  d.className = "sprite";
  d.style.width = size + "px";
  d.style.height = size + "px";
  d.style.backgroundImage = `url(../../assets/${sheet}_sheet.png)`;
  d.style.backgroundSize = `${512 * s}px ${640 * s}px`;
  d.style.backgroundPosition = `-${col * 128 * s}px -${row * 128 * s}px`;
  if (flip) d.style.transform = "scaleX(-1)";
  return d;
}
function place(id, sheet, col, row, size, flip) {
  document.getElementById(id).appendChild(sprite(sheet, col, row, size, flip));
}
