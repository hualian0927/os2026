#!/home/lhl/anaconda3/bin/python3
"""Live two-GDB driver for the actual formal hello kernel on matched QEMU4.

Images are current visible QWidget grabs of live PTY output, never log replay.
No guest register/memory writes, test backends or production source changes.
"""
from pathlib import Path
import os,sys,json,hashlib,re,subprocess,socket,time,shlex,signal,tempfile
import pexpect
os.environ.setdefault('QT_QPA_PLATFORM','xcb')
from PyQt5.QtWidgets import QApplication,QWidget,QVBoxLayout,QLabel,QTabWidget,QTextEdit
from PyQt5.QtGui import QFont,QTextCursor
from PyQt5.QtTest import QTest
ROOT=Path(__file__).resolve().parents[3];CODE=ROOT/'code'
OUT=Path((ROOT/'report/evidence/2026-12-04-dual-gdb/current-round.txt').read_text().strip())
QEMU=Path('/home/lhl/anaconda3/envs/os2026/bin/qemu-system-riscv64-debug').resolve()
SRC=QEMU.parents[2]
IMAGES=ROOT/'report/images';IMAGES.mkdir(exist_ok=True)
# A repeat must never replace the archived trace or its screenshot bytes.
if (OUT/'dual-summary.json').exists():
    OUT=Path(tempfile.mkdtemp(prefix='live-',dir=OUT))
    IMAGES=IMAGES/OUT.name;IMAGES.mkdir()
ENV=os.environ.copy();ENV.update(TERM='dumb',LC_ALL='C.UTF-8')
ENV['PATH']='/home/lhl/anaconda3/envs/os2026/bin:'+ENV.get('PATH','')
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def disassemble(elf,symbol):
    return subprocess.check_output(['riscv64-unknown-elf-objdump','-d','--disassemble='+symbol,str(elf)],env=ENV,text=True)
def instruction(asm,mnemonic):
    return int(re.search(r'^\s*([0-9a-f]+):.*\b'+mnemonic+r'\b',asm,re.M).group(1),16)

class Screen:
    def __init__(self):
        self.app=QApplication(sys.argv)
        if self.app.platformName()!='xcb' or not self.app.screens():raise RuntimeError('Visible X11 unavailable')
        self.win=QWidget();self.win.setWindowTitle('Lab5 | FORMAL hello | live guest + host GNU GDB')
        self.win.setStyleSheet('QWidget{background:#14202c;color:#edf4fc;} QTextEdit{background:#0c141e;} QLabel{padding:6px;color:#a8d8ff;}')
        layout=QVBoxLayout(self.win);self.title=QLabel('Actual formal image; QEMU 4.1.1 matching source; default QEMU 8.2.2 remains blocked')
        self.title.setWordWrap(True);layout.addWidget(self.title)
        self.tabs=QTabWidget();self.views=[]
        for label in ['Host GDB -> QEMU 4.1.1','Guest GDB -> formal uCore + hello']:
            view=QTextEdit();view.setReadOnly(True);view.setAcceptRichText(False)
            view.setFont(QFont('DejaVu Sans Mono',11));self.tabs.addTab(view,label);self.views.append(view)
        layout.addWidget(self.tabs);self.footer=QLabel('Live PTYs; no replay; no guest state writes; no backend fixtures')
        self.footer.setWordWrap(True);layout.addWidget(self.footer)
        self.win.resize(1700,1050);self.win.show();self.app.processEvents();self.records=[]
    def append(self,pane,text):
        v=self.views[pane];v.moveCursor(QTextCursor.End);v.insertPlainText(text.replace('\r',''))
        v.ensureCursorVisible();self.app.processEvents()
    def phase(self,pane,title):
        self.views[pane].clear();self.tabs.setCurrentIndex(pane);self.title.setText(title+' | FORMAL hello / matched QEMU 4.1.1')
        self.app.processEvents()
    def capture(self,name,pane,feed):
        self.tabs.setCurrentIndex(pane);self.footer.setText('Live process output: '+str(feed.path.relative_to(ROOT))+' | full original output retained')
        self.win.raise_();self.app.processEvents();QTest.qWait(180)
        path=IMAGES/(name+'.png');pix=self.win.grab()
        if pix.isNull() or not pix.save(str(path)):raise RuntimeError('Live screenshot failed')
        self.records.append({'image':str(path.relative_to(ROOT)),'method':'QWidget.grab of visible live GDB PTY frontend; no replay',
            'raw':str(feed.path.relative_to(ROOT)),'raw_prefix_bytes':feed.path.stat().st_size,'raw_prefix_sha256':sha(feed.path),'image_sha256':sha(path)})
        print('CAPTURED',name,flush=True)

class Sink:
    def __init__(self,screen,pane,path):self.screen=screen;self.pane=pane;self.path=path;self.file=path.open('w',buffering=1)
    def write(self,text):self.file.write(text);self.screen.append(self.pane,text)
    def flush(self):self.file.flush()
class Debugger:
    def __init__(self,screen,pane,exe,args,name):
        self.path=OUT/(name+'.log');self.sink=Sink(screen,pane,self.path)
        self.child=pexpect.spawn(str(exe),list(map(str,args)),env=ENV,cwd=str(CODE),encoding='utf-8',codec_errors='replace',timeout=25,dimensions=(70,180))
        self.child.logfile_read=self.sink;self.commands=[]
        (OUT/(name+'-launch.txt')).write_text(shlex.join([str(exe),*map(str,args)])+'\n')
        self.wait();self.cmd('set pagination off');self.cmd('set confirm off');self.cmd('set width 0');self.cmd('set style enabled off')
    def wait(self):self.child.expect_exact('(gdb) ');return self.child.before
    def cmd(self,command):self.commands.append(command);self.child.sendline(command);return self.wait()
    def go(self,command='continue'):self.commands.append(command);self.child.sendline(command)
    def interrupt(self):self.child.sendcontrol('c');return self.wait()
    def close(self):
        if self.child.isalive():self.child.close(force=True)

def main():
    userasm=disassemble(CODE/'obj/__user_hello.out','sys_getpid')
    kernelasm=disassemble(CODE/'bin/kernel','__trapret')
    ecall=instruction(userasm,'ecall');sret=instruction(kernelasm,'sret')
    nm=subprocess.check_output(['riscv64-unknown-elf-nm',str(CODE/'bin/kernel')],env=ENV,text=True)
    dispatcher=int(re.search(r'^([0-9a-f]+) T syscall$',nm,re.M).group(1),16)
    (OUT/'selected-disassembly.txt').write_text(userasm+'\n'+kernelasm)
    with socket.socket() as sock:sock.bind(('127.0.0.1',0));port=sock.getsockname()[1]
    args=['-machine','virt','-m','128M','-smp','1','-nographic','-bios','default','-kernel',str(CODE/'bin/ucore.img'),
        '-monitor','none','-serial','file:'+str(OUT/'qemu-console.log'),'-S','-gdb',f'tcp:127.0.0.1:{port}']
    screen=Screen();host=guest=None;result={'ecall':hex(ecall),'sret':hex(sret),'kernel_syscall':hex(dispatcher),'port':port,
        'qemu':str(QEMU),'qemu_source':str(SRC),'qemu_sha256':sha(QEMU),'kernel_sha256':sha(CODE/'bin/kernel'),
        'image_sha256':sha(CODE/'bin/ucore.img'),'user_elf_sha256':sha(CODE/'obj/__user_hello.out'),'scope':'FORMAL real hello process on QEMU4; NOT default QEMU8 pass'}
    try:
        host=Debugger(screen,0,'/usr/bin/gdb',['--args',QEMU,*args],'host')
        host.cmd('set print thread-events off');host.cmd('set debuginfod enabled off')
        host.cmd('info line helper_sret');host.cmd('list helper_sret');host.go('run')
        guest=Debugger(screen,1,'/home/lhl/anaconda3/envs/os2026/bin/gdb-multiarch',['bin/kernel'],'guest')
        guest.cmd('set architecture riscv:rv64');guest.cmd(f'target remote 127.0.0.1:{port}')
        guest.cmd('add-symbol-file obj/__user_hello.out');guest.cmd('info functions syscall')
        guest.cmd(f'hbreak *{ecall:#x}');guest.cmd('continue')
        assert hex(ecall)[2:] in guest.cmd('p/x $pc')
        screen.phase(1,'User ecall BEFORE execution: original user registers')
        guest.cmd('x/3i $pc');guest.cmd('info registers pc sp a0 a1 a2 a3 a4 a5')
        screen.capture('dual-01-user-before-ecall',1,guest.sink)
        # Stop in this selected call's real C dispatcher, not every Trap:
        # timer traps can otherwise steal an alltraps breakpoint.
        guest.cmd(f'hbreak *{dispatcher:#x}')
        host.interrupt();host.cmd(f'break trans_ecall if ctx->base.pc_next == {ecall:#x}')
        host.cmd(f'break riscv_raise_exception if exception == 8 && env->pc == {ecall:#x}')
        host.cmd('break riscv_cpu_do_interrupt if cs->exception_index == 8')
        host.go();guest.go('si');host.wait()
        screen.phase(0,'TCG translation of the selected ecall: generation, not runtime trap')
        host.cmd('p/x ctx->base.pc_next');host.cmd('bt 6');host.cmd('list');host.cmd('step');host.cmd('list')
        screen.capture('dual-02-host-ecall-translation',0,host.sink)
        host.cmd('continue')
        screen.phase(0,'Runtime exception raised by generated TCG code')
        host.cmd('p env->priv');host.cmd('p/x env->pc');host.cmd('p exception');host.cmd('bt 6');host.cmd('list')
        screen.capture('dual-03-host-runtime-exception',0,host.sink)
        host.cmd('continue')
        screen.phase(0,'Exception delegation BEFORE S-mode entry')
        host.cmd('set $observed_env = &((RISCVCPU *)cs)->env')
        host.cmd('tbreak cpu_helper.c:552');host.cmd('continue')
        host.cmd('p async');host.cmd('p cause');host.cmd('p/x deleg')
        host.cmd('p $observed_env->priv');host.cmd('p/x $observed_env->medeleg');host.cmd('p/x (($observed_env->medeleg >> 8) & 1)')
        host.cmd('p/x $observed_env->pc');host.cmd('p/x $observed_env->stvec');host.cmd('p/x $observed_env->mstatus');host.cmd('bt 5')
        screen.capture('dual-04-host-delegation-before',0,host.sink)
        host.cmd('finish')
        screen.phase(0,'Exception delegation AFTER S-mode entry')
        for command in ['p $observed_env->priv','p/x $observed_env->pc','p/x $observed_env->sepc','p/x $observed_env->scause','p/x $observed_env->mstatus']:
            host.cmd(command)
        screen.capture('dual-05-host-s-mode-entry',0,host.sink)
        host.cmd('disable breakpoints');host.go();guest.wait()
        assert hex(dispatcher)[2:] in guest.cmd('p/x $pc')
        screen.phase(1,'Actual kernel syscall dispatcher, distinct from user inline wrapper')
        guest.cmd('x/3i $pc');guest.cmd('p current->pid');guest.cmd('p/x *current->tf');guest.cmd('bt 4')
        assert '0x12' in guest.cmd('p/x current->tf->gpr.a0')
        assert hex(ecall+4)[2:] in guest.cmd('p/x current->tf->epc')
        screen.capture('dual-06-kernel-dispatcher',1,guest.sink)
        guest.cmd(f'hbreak *{sret:#x}');guest.cmd('continue')
        screen.phase(1,'Actual sret BEFORE return: getpid result and advanced sepc')
        guest.cmd('x/i $pc');guest.cmd('info registers pc sp a0 sepc scause sstatus sscratch')
        screen.capture('dual-07-guest-before-sret',1,guest.sink)
        # QEMU4 may step through a privilege-changing helper rather than stop
        # at its target. A real target breakpoint makes the observation exact.
        guest.cmd(f'hbreak *{ecall+4:#x}');guest.cmd('disable 2')
        host.interrupt();host.cmd(f'break trans_sret if ctx->base.pc_next == {sret:#x}')
        host.cmd(f'break helper_sret if cpu_pc_deb == {sret:#x} && env->sepc == {ecall+4:#x}')
        host.go();guest.go('si');host.wait()
        screen.phase(0,'TCG translation of sret: helper generation')
        host.cmd('p/x ctx->base.pc_next');host.cmd('bt 6');host.cmd('list')
        screen.capture('dual-08-host-sret-translation',0,host.sink)
        host.cmd('continue')
        screen.phase(0,'Runtime sret BEFORE checks and privilege restoration')
        host.cmd('set $return_env = env');host.cmd('p env->priv');host.cmd('p/x env->sepc');host.cmd('p/x env->mstatus');host.cmd('p/x env->misa');host.cmd('list');host.cmd('bt 4')
        screen.capture('dual-09-host-sret-runtime-before',0,host.sink)
        host.cmd('tbreak op_helper.c:90');host.cmd('continue')
        host.cmd('next');host.cmd('next')
        screen.phase(0,'sret checks passed: target privilege, alignment and TSR from actual helper')
        host.cmd('p/x retpc');host.cmd('p prev_priv')
        host.cmd('p/x (env->mstatus & 0x400000)');host.cmd('p/x (env->misa & 4)')
        host.cmd('p/x mstatus');host.cmd('list')
        screen.capture('dual-09a-host-sret-checks',0,host.sink)
        host.cmd('finish')
        screen.phase(0,'Runtime sret AFTER helper: actual QEMU4 status, before caller stores returned PC')
        host.cmd('p $return_env->priv');host.cmd('p/x $return_env->mstatus');host.cmd('p/x $return_env->pc')
        screen.capture('dual-10-host-sret-runtime-after',0,host.sink)
        host.cmd('disable breakpoints');host.go();guest.wait()
        screen.phase(1,'Return to real U-mode instruction after ecall')
        guest.cmd('x/3i $pc');guest.cmd('info registers pc sp a0')
        assert hex(ecall+4)[2:] in guest.cmd('p/x $pc')
        assert re.search(r'= 2\b',guest.cmd('p $a0'))
        host.interrupt();host.cmd('p $return_env->priv');host.cmd('p/x $return_env->pc');host.cmd('p/x $return_env->mstatus');host.go()
        screen.capture('dual-11-user-returned',1,guest.sink)
        guest.cmd('delete breakpoints');guest.cmd('detach')
        # Leave the real hello workload unmodified and observe normal init reaping.
        deadline=time.monotonic()+6
        while time.monotonic()<deadline:
            if 'init check memory pass.' in (OUT/'qemu-console.log').read_text(errors='replace'):break
            time.sleep(.05)
        text=(OUT/'qemu-console.log').read_text(errors='replace')
        assert 'hello pass.' in text and 'init check memory pass.' in text
        result['real_hello_and_reaping_passed']=True
        result['dual_connected_and_ecall_sret_observed']=True
    except Exception as exc:
        result['error']=repr(exc);raise
    finally:
        result['screenshots']=screen.records
        for name,debugger in [('guest',guest),('host',host)]:
            if debugger:
                (OUT/(name+'-commands.json')).write_text(json.dumps(debugger.commands,indent=2))
                debugger.close()
        (OUT/'dual-summary.json').write_text(json.dumps(result,ensure_ascii=False,indent=2))
        screen.win.close()
    print('FORMAL_QEMU4_DUAL_GDB_COMPLETE',OUT,flush=True)
if __name__=='__main__':main()
