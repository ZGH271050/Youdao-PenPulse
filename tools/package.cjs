// Use the installed toolchain's local build steps directly, without network services.
const path = require('path')
const fs = require('fs')
const src = path.resolve(process.argv[2], 'src')
const get = name => require(path.join(src, name))
const root = path.resolve(__dirname, '../ui')
process.chdir(root)
const info = get('libs/appinfo')
async function main() {
  if (!(await info.init(root))) throw Error('invalid UI directory')
  for (const dir of [info.getFalconBuildDir(), info.getBuildTempFileDir()]) {
    if (path.dirname(dir)!==root || !['.falcon_','.falcon_tmp'].includes(path.basename(dir))) throw Error('unexpected build path')
    if (fs.existsSync(dir) && fs.lstatSync(dir).isSymbolicLink()) throw Error('unexpected link')
    fs.rmSync(dir, {recursive:true, force:true})
    fs.mkdirSync(dir)
  }
  await get('steps/build')({minify:false})
  // qjsc is an ANSI executable. Both the executable and its working directory
  // need ASCII names on a Chinese Windows installation.
  const stage = path.resolve(process.env.LOCALAPPDATA,'PenPulseBuild')
  const compiler = 'qjsc20200705.exe'
  for (const name of [compiler,'libgcc_s_dw2-1.dll','pthreadGC-3.dll'])
    fs.copyFileSync(path.join(src,'../cli-libs/aiot-qjsc-tool/assets/bin/win32',name),path.join(stage,name))
  const file = path.join(info.getFalconBuildDir(),'app.js')
  fs.copyFileSync(file,path.join(stage,'app.js'))
  const imports = get('libs/share').internalModules.flatMap(id => ['-M',id])
  require('child_process').execFileSync(path.join(stage,compiler),
    [...imports,'-m','-N','pulse','-o','app.c','-c','app.js'],{cwd:stage,stdio:'inherit'})
  const raw=fs.readFileSync(path.join(stage,'app.c'),'utf8')
  const parts=raw.match(/const uint8_t pulse\[(\d+)\] = \{([^}]+)\}/)
  if (!parts) throw Error('unexpected qjsc output')
  const data=Buffer.from(parts[2].match(/0x[0-9a-f]+/gi).map(x=>parseInt(x,16)))
  if (data.length!==Number(parts[1])) throw Error('incomplete bytecode')
  fs.writeFileSync(file+'.bin',data)
  fs.unlinkSync(file)
  await get('steps/manifest').generate()
  await get('steps/pack').pack()
  fs.copyFileSync(info.getAmrPath(),path.resolve(root,'../out/PenPulse.amr'))
}
main().catch(err => {console.error(err);process.exitCode=1})
