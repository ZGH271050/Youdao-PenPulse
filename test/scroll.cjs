// Run the actual gesture handlers with a deterministic clock and native row bounds.
const assert = require('node:assert/strict')
const fs = require('node:fs')
const vm = require('node:vm')
const path = require('node:path')
const source = fs.readFileSync(path.join(__dirname, '../ui/src/pages/index/index.vue'),'utf8')
  .split('<script>')[1].split('</script>')[0]
  .replace("import render from 'penpulse'",'').replace('export default','const component =')
function setup(offset=10, tab=8) {
  let time = 1000, id = 0
  const jobs = new Map(), moves = []
  const box = {
    Date: {now: () => time}, console,
    setTimeout(fn,ms) { jobs.set(++id,{fn,ms}); return id },
    clearTimeout(i) { jobs.delete(i) },
    render(buf,cmd,delta,y) {
      if (cmd===5) {
        const before = offset
        offset = Math.max(0,Math.min(100,offset+delta))
        moves.push({time,delta,y})
        if (before===offset) return 2
      }
      return tab
    }
  }
  vm.runInNewContext(source + '\nctx={putImageData(){}};image={data:{}};active=true;page='+tab+';this.handlers=component.methods',box)
  function touch(method,y,dt=0,x=200) {
    time+=dt
    box.handlers[method]({changedTouches:[{pageX:x,pageY:y}]})
  }
  function next() {
    const [key,{fn,ms}] = jobs.entries().next().value
    jobs.delete(key)
    time+=ms
    fn()
  }
  function swipe(dt,dir=1,x=200,hold=15) {
    const y=dir>0 ? 155:75
    touch('press',y,0,x)
    for(let i=1;i<=4;i++) touch('move',y-dir*20*i,dt,x)
    touch('lift',y-dir*80,hold,x)
    moves.length=0
  }
  function finish() {
    for(let i=0;i<8 && jobs.size;i++) next()
    assert.equal(jobs.size,0)
    return moves.map(m=>m.delta)
  }
  return {touch,next,swipe,finish,moves}
}
for (const dir of [1,-1]) {
  const fast=setup()
  fast.swipe(20,dir)
  assert.deepEqual(fast.finish(),Array(6).fill(dir))
  const times=fast.moves.map(m=>m.time)
  for(let i=2;i<times.length;i++) assert.ok(times[i]-times[i-1]>times[i-1]-times[i-2])
  const medium=setup()
  medium.swipe(45,dir)
  assert.deepEqual(medium.finish(),[dir,dir,dir])
  const gentle=setup()
  gentle.swipe(70,dir)
  assert.deepEqual(gentle.finish(),[dir])
  const slow=setup()
  slow.swipe(100,dir)
  assert.deepEqual(slow.finish(),[])
  // 80 pixels is three snapped rows. Only the boundary probe remains.
  const edge=setup(dir>0?97:3)
  edge.swipe(20,dir)
  assert.deepEqual(edge.finish(),[dir])
}
for (const action of ['press','cancel','pause','release']) {
  const v=setup()
  v.swipe(25)
  v.next()
  v.touch(action,100)
  assert.deepEqual(v.finish(),[1])
}
const bar=setup()
bar.swipe(20,1,535)
assert.deepEqual(bar.finish(),[])
const hold=setup()
hold.swipe(20,1,200,150)
assert.deepEqual(hold.finish(),[])
const reverse=setup()
reverse.touch('press',155)
reverse.touch('move',100,45)
reverse.touch('move',110,20)
reverse.touch('lift',110,10)
reverse.moves.length=0
assert.deepEqual(reverse.finish(),[])
const system=setup(0,16)
system.swipe(20)
assert.deepEqual(system.finish(),[])
console.log('OK: row inertia, deceleration, direction, bounds, interruption, scrollbar, hold and system tab')
