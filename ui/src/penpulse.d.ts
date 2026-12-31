declare module "penpulse" {
  // sample, tap, foreground exit, enter, horizontal swipe, vertical scroll
  export default function render(buffer: ArrayBuffer | null, action: 0 | 1 | 2 | 3 | 4 | 5, x: number, y: number): number
}
