// Run with Node.js: node racing/tests/test_replay_viewer.js
// Exercise the actual viewer script with a small mock DOM and canvas.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

function suite(file) {
  const canvas = new Proxy({}, {get: (obj,key) => obj[key] || (()=>{})});
  const elems = new Map(['c','s','p','f','t','v'].map(id=>[id, {value: 0, disabled: false}]));
  elems.get('c').getContext = ()=>canvas;
  elems.get('v').value = 13.3;
  const ctx = vm.createContext({
    document: {getElementById: id=>elems.get(id)}, performance:{now:()=>0},
    innerWidth:1000, innerHeight:800, requestAnimationFrame:()=>{},
  });
  const script = fs.readFileSync(file,'utf8').split('<script>')[1].split('</script>')[0];
  vm.runInContext(script,ctx);
  const base = {map:'test track',mode:'duel',team:[0,1],seats:['a','b'],
    rank:[2,1],track:[[1000,2000]],why:'犯规',fault:['timeout',''],turns:[]};
  ctx.onkeydown({key:'ArrowRight'});
  ctx.load(JSON.stringify(base));
  ctx.draw(20);
  assert.equal(elems.get('s').max,0);
  assert.equal(elems.get('s').disabled,true);
  assert.equal(elems.get('p').disabled,true);
  assert.match(elems.get('t').textContent,/0\/0.*a:2.*b:1.*timeout/);
  ctx.onkeydown({key:'ArrowRight'});
  ctx.onkeydown({key:'ArrowLeft'});
  elems.get('p').onclick();
  assert.equal(vm.runInContext('T',ctx),0);
  assert.equal(vm.runInContext('play',ctx),false);
  const frame = [[1000,2000,0,0,0,1,3000,4000,0,0,0,1],[0,0,0,0,0,0],{}];
  ctx.load(JSON.stringify({...base,turns:[frame,frame],why:'结束',fault:['','']}));
  ctx.draw(20);
  assert.equal(elems.get('s').max,1);
  assert.equal(elems.get('s').disabled,false);
  assert.equal(elems.get('p').disabled,false);
  assert.match(elems.get('t').textContent,/第 [01]\/2 回合.*结束/);
  console.log('PASS '+path.basename(path.dirname(file))+' zero-frame + normal replay');
}
for (const stage of ['阶段一','阶段二']) {
  suite(path.join(__dirname,'..','workspace',stage,'viewer.html'));
}
