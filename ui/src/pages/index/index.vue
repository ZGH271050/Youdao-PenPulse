<template>
  <div class="root">
    <canvas ref="canvas" :width="560" :height="170" class="screen"></canvas>
    <div class="screen" @touchstart="press" @touchmove="move" @touchcancel="cancel" @touchend="lift"></div>
    <text v-if="failed" class="error">无法加载性能数据，请退出后重试</text>
  </div>
</template>
<style scoped>
.root { width: 560px; height: 170px; position: relative; background-color: #0b111a; overflow: hidden; }
.screen { width: 560px; height: 170px; position: absolute; left: 0; top: 0; }
.error { position: absolute; left: 20px; top: 60px; font-size: 18px; color: #f3f7fc; }
</style>
<script>
import render from 'penpulse'
let ctx, image, timer, start, listener, active = false
let period = 2000
let page = 0, dragged = false, lastY = 0, movedAt = 0
const rowHeight = 23
let coastTimer = null, trail = []
function stopCoast() {
  if (coastTimer !== null) clearTimeout(coastTimer)
  coastTimer = null
  trail = []
}
function track(y, now) {
  const last = trail[trail.length-1]
  if (last && y === last.y) return
  if (last && (now < last.time || now-last.time > 160)) trail = []
  trail.push({y, time: now})
  while (trail.length > 2 && now-trail[0].time > 115) trail.shift()
}
function coast(view) {
  if (trail.length < 2) return
  const first = trail[0], last = trail[trail.length-1]
  const distance = first.y - last.y
  const age = Date.now() - last.time
  if (age < 0 || age > 100 || Math.abs(distance) < 17) return
  // Ignore a flick followed by a deliberate reversal just before release.
  if ((trail[trail.length-2].y-last.y)*distance < 0) return
  const speed = Math.abs(distance) / Math.max(36,last.time-first.time+Math.max(0,age-55))
  if (speed < 0.23) return
  const steps = Math.min(5,1+Math.floor((speed-0.23)/0.16))
  // Give deliberate flicks one more row without speeding up the first step.
  let remaining = steps + (speed >= 0.34 ? 1 : 0)
  const direction = distance > 0 ? 1 : -1
  let delay = 80-steps*9
  const step = () => {
    coastTimer = null
    if (!active || start || page !== 8 || !view.paint(5,direction,-1)) return
    delay += 18
    if (--remaining > 0) coastTimer = setTimeout(step,delay)
  }
  coastTimer = setTimeout(step,delay)
}
function point(e) {
  const t = e && e.changedTouches && e.changedTouches[0]
  if (!t) return null
  return [Math.round(t.pageX == null ? t.clientX : t.pageX), Math.round(t.pageY == null ? t.clientY : t.pageY)]
}
export default {
  data() {return {failed: false}},
  mounted() {
    listener = e => {
      const event = e && (e.data || e)
      if (event && event.visible === false) this.pause()
      if (event && event.visible === true) this.wake()
    }
    $falcon.on('pulse.visible',listener)
    this.wake()
  },
  methods: {
    paint(cmd, x, y) {
      if (!active) return
      try {
        const back = render(image.data.buffer, cmd, x || 0, y || 0)
        if (back === 1) {
          this.pause()
          $falcon.closeApp()
          return
        }
        period = (back & 4) ? 2000 : 1000
        if (!(back & 2)) page = back & 24
        if (!(back & 2) || this.failed) ctx.putImageData(image, 0, 0)
        this.failed = false
        return !(back & 2)
      } catch(e) {
        console.warn('[PenPulse] ' + e)
        this.failed = true
      }
    },
    schedule(ms) {
      if (timer) clearTimeout(timer)
      timer = setTimeout(() => {
        if (!active) return
        this.paint(0)
        if (active) this.schedule(period)
      },ms)
    },
    wake() {
      if (active || !this.$refs.canvas) return
      try {
        ctx = globalThis.createCanvasContext(this.$refs.canvas)
        image = ctx.getImageData(0,0,560,170)
        active = true
        this.paint(3)
        this.schedule(430)
      } catch(e) {
        this.failed = true
        console.warn('[PenPulse] ' + e)
      }
    },
    pause() {
      stopCoast()
      if (timer) clearTimeout(timer)
      timer = null
      if (active) render(null,2,0,0)
      active = false
      start = null
    },
    release() {
      this.pause()
      if (listener) $falcon.off('pulse.visible',listener)
      listener = ctx = image = null
    },
    press(e) {
      stopCoast()
      start = point(e)
      dragged = false
      movedAt = 0
      if (start) lastY = start[1]
      if (start && page === 8 && start[1] >= 69 && start[0] < 521) track(lastY,Date.now())
    },
    drag(end, final) {
      if (page !== 8 || !start || start[1] < 69 || !end) return
      const dy = end[1] - start[1], dx = end[0] - start[0]
      const now = Date.now()
      if (start[0] < 521) track(end[1],now)
      if (!dragged && (Math.abs(dy)<12 || Math.abs(dy)<=Math.abs(dx))) return
      dragged = true
      if (!final && now - movedAt < 40) return
      if (start[0] >= 521) this.paint(5,0,Math.max(0,end[1]))
      else {
        const rows = Math.round((lastY - end[1])/rowHeight)
        if (!rows) return
        this.paint(5,rows,-1)
        lastY -= rowHeight*rows
      }
      movedAt = now
    },
    move(e) { this.drag(point(e),false) },
    cancel() { stopCoast(); start = null },
    lift(e) {
      if (!start) return
      const [x,y] = start
      const end = point(e)
      this.drag(end,true)
      start = null
      if (!end) return
      if (dragged) {
        if (page === 8 && x < 521) coast(this)
        return
      }
      const dx = end[0]-x, dy = end[1]-y
      if (page === 16 && Math.abs(dy)>35 && Math.abs(dy)>Math.abs(dx)) this.paint(5,dy<0?1:-1,-1)
      else if (Math.abs(dx)>65 && Math.abs(dy)<45) this.paint(4,dx)
      else if (Math.abs(dx)<22 && Math.abs(dy)<22) this.paint(1,x,y)
    }
  }
}
</script>
