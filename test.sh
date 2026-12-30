part()
{
	dir=$(mktemp -d)
	trap 'kill $qemu 2> /dev/null; rm -r "$dir"' EXIT
	mkdir -p "$dir/disk/EFI/BOOT"
	cp BOOTX64.EFI "$dir/disk/EFI/BOOT"
	mkfifo "$dir/monitor" "$dir/typed" "$dir/events.in" "$dir/events.out"
	exec 3<> "$dir/monitor" 4<> "$dir/typed" 5<> "$dir/events.in" 6<> "$dir/events.out"
	$1
}

shown()
{
	last=$(grep -an BdsDxe "$dir/serial" | tail -n 1 | cut -d : -f 1)
	tail -n +$((last + 1)) "$dir/serial" | tail -c +$((seen + 1))
}

expect()
{
	printf '%s\n%b> ' "$2" "${3:+$3\n}" > "$dir/expected"
	tries=0
	until shown | cmp -s - "$dir/expected" || [ $tries -eq "${4:-100}" ]; do
		sleep 0.05
		tries=$((tries + 1))
	done
	sleep 0.1
	if ! kill -0 $qemu 2> /dev/null || ! shown | cmp -s - "$dir/expected"; then
		echo "$1: failed"
		cat "$dir/errors"
		shown | diff -a "$dir/expected" -
		exit 1
	fi
	echo "$1: ok"
	skip
}

skip()
{
	seen=$((seen + $(shown | wc -c)))
}

count()
{
	tries=0
	until [ "$(shown | grep -ac "$2")" = $3 ] || [ $tries -eq 100 ]; do
		sleep 0.05
		tries=$((tries + 1))
	done
	if [ $tries -eq 100 ]; then
		echo "$1: failed"
		shown
		exit 1
	fi
	echo "$1: ok"
	skip
}

enter()
{
	printf '%s\r' "$2" >&4
	expect "$1" "$2" "$3"
}

press()
{
	for key; do
		echo "sendkey $key 10" >&3
		sleep 0.02
	done
	sleep 0.3
}

event()
{
	printf '{"execute":"input-send-event","arguments":{"events":[%s]}}\n' "$1" >&5
	sleep 0.05
}

point()
{
	event "$(printf '{"type":"abs","data":{"axis":"x","value":%d}},{"type":"abs","data":{"axis":"y","value":%d}}' \
		$((($1 * 2 + 1) * 16384 / 1280)) $((($2 * 2 + 1) * 16384 / 800)))"
}

button()
{
	event "$(printf '{"type":"btn","data":{"down":%s,"button":"%s"}}' $1 ${2:-left})"
}

click()
{
	point $1 $2
	button true $3
	button false $3
	sleep 0.2
}

drag()
{
	point $1 $2
	button true
	point $3 $4
	button false
	sleep 0.2
}

code()
{
	as -o "$dir/code.o" && objcopy -O binary "$dir/code.o" "$dir/code"
	od -An -v -tx1 "$dir/code" | tr -d '\n' | sed 's/ /\\x/g'
}

boot()
{
	seen=0
	: > "$dir/serial"
	timeout 50 qemu-system-x86_64 -accel kvm -accel tcg -bios OVMF.fd -nic none \
		-display none -no-reboot -monitor stdio -serial chardev:serial \
		-chardev "file,id=serial,path=$dir/serial,input-path=$dir/typed" \
		-chardev "pipe,id=events,path=$dir/events" -qmp chardev:events $machine ${user:+-netdev "$user"} \
		-drive "if=virtio,format=raw,readonly=on,file=fat:$dir/disk" \
		${1:+-drive "if=none,id=log,format=raw,file=$dir/$1" -device nvme,serial=log,drive=log} \
		< "$dir/monitor" > /dev/null 2> "$dir/errors" &
	qemu=$!
	echo '{"execute":"qmp_capabilities"}' >&5
}

ready()
{
	expect boot 'welcome to netlist.' '' 600
}

again()
{
	tries=0
	until shown | grep -aq '^> $' || [ $tries -eq 600 ]; do
		sleep 0.05
		tries=$((tries + 1))
	done
	if [ "$(shown | grep -a .)" != '> ' ]; then
		echo "$1: failed"
		shown
		exit 1
	fi
	echo "$1: ok"
	skip
}

halt()
{
	kill -9 $(pgrep -P $qemu)
	wait $qemu 2> /dev/null || true
}

partition()
{
	truncate -s "$2" "$dir/$1"
	printf 'label: gpt\ntype=%s\n' "$3" | PATH=$PATH:/usr/sbin sfdisk -q "$dir/$1"
}

wires()
{
	spin=$(code <<-'END'
		mov $0, %edi
		lea name(%rip), %rdi
		mov $14, %esi
		mov $0, %eax
		int $48
		mov $400000000, %rcx
	1:	dec %rcx
		jnz 1b
		xor %edi, %edi
		lea text(%rip), %rsi
		mov $5, %edx
		mov $2, %eax
		int $48
		mov $5, %eax
		int $48
	name:	.asciz "print"
	text:	.ascii "done\n"
	END
	)
	poke=$(printf 'mov $1, %%edi\nmovb $1, 0x200000\n' | code)
	stuck=$(code <<-'END'
		mov $0, %edi
		lea name(%rip), %rdi
		mov $13, %esi
		mov $0, %eax
		int $48
	1:	jmp 1b
	name:	.asciz "serial"
	END
	)

	boot
	ready
	enter programs 'lc(silk)' 5
	enter programs "a = \"$spin\"; b = a; c = \"$poke\"; names; programs" 'a b c\nsh wm nib show cc grep lc calc sort swap cal clock net fetch web draw plot install a b c'
	enter programs 'c' 'c: fault 0xe at 0x5'
	printf 'a; b\r' >&4
	count programs 'done$' 2
	printf 'a()\r' >&4
	sleep 0.1
	printf '\003' >&4
	expect programs 'a()'
	enter programs 'cut a; cut b; cut c; names; a' 'no wire a'
	enter programs "stuck = \"$stuck\"; open stuck"
	for zero in $(seq 40); do
		printf 0 >&4
		sleep 0.02
	done
	printf '7\r' >&4
	expect programs "$(printf '%041d' 7)" 7
	enter programs 'cut stuck'

	enter wires '1 + 2 * 3; {"a", 1 < 2 ? "b" : "c", -4}; 1 / 0; 5' '7\nab-4\ndivision by zero'
	enter wires 'p = 0; wire q = p + 1; wire p = q * 2' 'p would feed itself'
	enter wires 'p = 4; q; wire q = 7; p = 9; q; wire q = p; q' '5\n7\n9'
	enter wires "c = 1; $(for i in 1 2 3 4 5 6 7 8 9; do printf 'wire c%d = c%d + 1; ' $i $((i - 1)); done | sed 's/c0/c/')c9; c = 100; c9" '10\n109'
	enter wires 'wire c = "x"' 'c is a number'
	enter wires 'cut c1' 'c2 needs c1'
	enter wires 'c1 = 5; c9; cut c; c' '13\nno wire c'
	enter wires 'wire now = time; now == time; now = "stop"; now; time = 5' '1\nstop\ntime is a text'
	enter wires 'cut time' 'time is not yours'
	enter wires '9x = 5' 'unexpected x = 5'
	enter wires 'sh = 5' 'sh is a program'
	enter wires 'a.b = 5; a.b + 1; 5 hi' 'unexpected hi'
	enter wires '"\' 'unclosed string'
	enter wires 'from = seconds; n = 0; wire late = seconds - from; print = "hi\n"' 'hi'
	sleep 2
	enter wires 'late >= 2 && late < 5' 1
	enter wires '{"late", "      seconds from              = ", late, "\n"} == grep({"late", "  "}, wires)' 1
	enter wires 'text = "open x\nclose x\nx"'
	sleep 0.3
	enter wires 'grep("= open x close x", wires) != ""; grep("open x close x ", wires) == ""; text = ""' '1\n1'

	enter programs 'notes = "buy milk\ncall bob\nsleep\n"; lc(notes); lc(grep("l", notes)); lc("a\nb")' '3\n3\n2'
	enter programs 'lc(1)' 'lc wants a text for text'
	enter programs 'lc("a", "b")' 'too many values for lc'
	enter programs 'wire n = lc(notes)' 'lc() only runs at the prompt'
	enter programs 'nope(1)' 'no program nope'
	enter programs 'grep("up ", silk) != ""; lost' '1\n0'

	enter run 'run = "me\n2 * 21\nx = 3\n\nx + 1; 5 there"'
	enter run 'ran' 'me\nunexpected there'
	enter run 'run = "me\n2 * 21\nx = 3\n\nx + 1; nope"'
	enter run 'ran; x' 'me\n42\n4\nno wire nope\n3'
	enter run "z = \"$(printf '%0100d' 0)\"; run = {\"me\\n\", z, z, z, z, z, z, z, z, z, z, z}"
	enter run 'ran' 'me\nline too long'
	enter run 'heard = cc("char got[99];\nlong all;\nint main(void)\n{\n\tint in = wire(\"ran\", IN | TEXT | EVENT), out = wire(\"all\", OUT | TEXT);\n\n\tfor (;;) {\n\t\twait();\n\t\tall += read(in, got + all, 50);\n\t\tput(out, got, all);\n\t}\n}\n"); errors; open heard'
	enter run 'run = "a\n1"; run = "b\ny = 2"; run = "c\ny + 1"'
	enter run 'all; cut heard' 'a\n1\nb\nc\n3'

	press h i x backspace spc equal equal spc 1 left left left left left shift-c ret
	expect keys "$(printf 'hix\b \b == 1\b\b\b\b\bC == 1\b\b\b\b\b')" 'no wire hiC'
}

disk()
{
	partition ours 4M 54F90043-8FC5-42A3-B361-FCE2E111AB75
	boot ours
	ready
	enter disk 'n = 5; n = 6; wire m = n + 1; notes = "one\n"; notes = {notes, "two\n"}; find = "tw"'
	enter disk 'gone = 1; cut gone; wire off = n; off = 3; wire was = n; cut was; wire last = seconds; last = 7'
	enter disk 'twice = cc("int main(void)\n{\n\tlong n;\n\n\tget(wire(\"in\", IN), &n, 8);\n\tn *= 2;\n\tput(wire(\"out\", OUT), &n, 8);\n}\n"); twice(4)' 8
	enter disk 'says = cc("int main(void)\n{\n\tput(wire(\"print\", OUT | TEXT | EVENT), \"once\\n\", 5);\n}\n")'
	printf 'open says\r' >&4
	count disk 'once$' 1
	enter disk 'starts = 0; source = "int main(void)\n{\n\tint starts = wire(\"starts\", IN | OUT);\n\tlong n;\n\n\tget(starts, &n, 8);\n\tn++;\n\tput(starts, &n, 8);\n\tfor (;;)\n\t\twait();\n}\n"; stays = cc(source); open stays'
	enter disk 'starts; stays = cc({source, "int more = 1;\n"}); cut says; cut source' 1
	enter disk 'starts' 2
	enter disk 'open notes; open clock; open seconds; open m; close m; open grep; wires.old = windows; windows == wires.old' 1
	halt
	boot ours
	again disk
	sleep 0.3
	enter disk 'starts; editing; lines' '3\nnotes\n2'
	enter disk 'grep("gone = 1; cut", history) != ""' 1
	enter disk 'n; m; notes; twice(5)' '6\n7\none\ntwo\n10'
	enter disk 'n = 10; m; n = 6; off; last' '11\n3\n7'
	enter disk 'windows == wires.old; focus; names' '1\ngrep\nn m notes off last twice starts wires.old stays'
	enter disk '{grep({"tw", "o"}, screen) != "", grep(time, screen) != "", grep("seconds.picture", screen) != ""}' 111
	enter disk 'gone' 'no wire gone'
	enter disk 'was' 'no wire was'
	enter disk 'cut m; i = 0; big = "0123456789abcdef"; big = {big, big, big, big}'
	enter disk 'big = {big, big, big, big, big, big, big, big}; big = {big, big, big, big, big, big, big, big}'
	for turn in 1 2 3 4 5; do
		enter disk 'i = i + 1; big = {big, i}; i = i + 1; big = {big, i}; i = i + 1; big = {big, i}; i = i + 1; big = {big, i}'
	done
	halt
	boot ours
	again disk
	enter disk 'i; grep("abcdef1234567891011121314151617181920", big) == {big, "\n"}; notes; n; twice(6)' '20\n1\none\ntwo\n6\n12'
	enter disk 'm' 'no wire m'
	enter disk 'starts' 4
}

full()
{
	partition small 232K 54F90043-8FC5-42A3-B361-FCE2E111AB75
	boot small
	ready
	enter full 'a = "0123456789abcdef"; a = {a, a, a, a}; a = {a, a, a, a, a, a, a, a}; a = {a, a, a, a, a, a, a, a}; a = {a, a, a, a, a, a, a, a}'
	enter full 'b = a'
	enter full 'c = b' 'disk full'
	enter full 'd = 1; d = 2'
	enter full 'a = {a, a}; 5' 'disk full'
	enter full 'cut b; c = a; c = {"x", c}'
	enter full 'e = c' 'disk full'
	enter full 'wire e = c; a = {a, "1"}; cut e'
	halt
	boot small
	again full
	enter full '{"x", a, "\n"} == {c, "1\n"}; d; e' '1\n2\nno wire e'
}

foreign()
{
	partition theirs 4M linux
	cp "$dir/theirs" "$dir/before"
	boot theirs
	ready
	enter foreign 'n = 1; n = 2; notes = "one"; open notes; n' 2
	halt
	cmp "$dir/theirs" "$dir/before" && echo 'foreign: ok'
}

cell()
{
	echo $((681 + $1 * 12)) $((31 + $2 * 24))
}

editor()
{
	boot
	ready
	enter edit 'two = "other\n"; one = "one\ntwo\n"; open one; text == one; editing; line' '1\none\n1'
	press down right shift-x delete end ret tab a ret b backspace up up up home 0
	enter edit 'one == "0one\ntXo\n\ta\n\t\n"; text == one; lines; line' '1\n1\n4\n1'
	enter edit 'grep("0\x0eone", screen); grep(" \x20      a", screen)' '0\0016one\n        a'
	press ctrl-z ctrl-z ctrl-z ctrl-z ctrl-z ctrl-z ctrl-z ctrl-z ctrl-z ctrl-z
	enter edit 'one == "one\ntwo\n"' 1
	press ctrl-y ctrl-y ctrl-y ctrl-y ctrl-y ctrl-y ctrl-y ctrl-y ctrl-y ctrl-y
	enter edit 'one == "0one\ntXo\n\ta\n\t\n"' 1
	press ctrl-home shift-down ctrl-x ctrl-end ctrl-v ctrl-v
	enter edit 'copied; one == "tXo\n\ta\n\t\n0one\n0one\n"; line' '0one\n1\n6'
	press ctrl-home ctrl-shift-right
	enter edit 'selected; grep("\x11", screen)' 'tXo\n\0021tXo\0021\0016 '
	press shift-end ctrl-shift-end shift-z z backspace
	enter edit 'one; selected == ""' 'Z\n1'
	press ctrl-z ctrl-z
	enter edit 'one == "tXo\n\ta\n\t\n0one\n0one\n"' 1

	enter edit 'one = "alpha beta\ngamma delta\nlast beta\n"; text == one' 1
	click $(cell 7 1)
	press shift-x
	enter edit 'grep("X", one); line' 'alpha bXeta\n1'
	press ctrl-z
	drag $(cell 6 1) $(cell 5 2)
	enter edit 'selected; line' 'beta\ngamma\n2'
	click $(cell 1 3)
	click $(cell 1 3)
	enter edit 'selected' last
	click $(cell 2 3)
	enter edit 'selected' 'last beta'
	click $(cell 2 3)
	enter edit 'selected == one' 1
	point $(cell 1 1)
	button true
	point $(cell 3 1)
	press ctrl-f ctrl-f
	button false
	point $(cell 8 3)
	button true
	enter edit 'selected; line' 3
	button false
	click $(cell 7 1)
	click $(cell 7 1)
	click $(cell 30 0)
	click $(cell 41 0)
	enter edit 'copied; line; selected; find; found' 'beta\n3\nbeta\nbeta\nalpha beta\nlast beta'
	click $(cell 22 0)
	click $(cell 35 0)
	enter edit 'grep("X", one)' 'alpha bXbetaeta'
	click $(cell 16 0)
	click $(cell 16 0)
	enter edit 'grep("beta", one)' 'alpha beta\nlast beta'
	enter edit 'find = "delta"; line; selected' '2\ndelta'
	enter edit 'replace = "dots"; one; selected' 'alpha beta\ngamma dots\nlast beta\ndots'
	enter edit 'open console; focus; go = 3; focus; line; one = {"first\n", one}; line' 'console\none\n3\n4'
	enter edit 'text = "x"; selected = "y"; text == one; one == {"first\nalpha beta\ngamma dots\nlast beta\n"}' '1\n1'
	enter edit 'go = 99; line; go = 99; line; go = 2; go = 2; line' '5\n5\n2'

	enter edit 'one = "see two\n1 + 2\nx = \"q\"\n"'
	click $(cell 1 2) middle
	enter edit 'one; line' 'see two\n1 + 2\n3\nx = "q"\n1'
	click $(cell 1 4) middle
	press ctrl-end 7 shift-8 6 ctrl-r 5
	enter edit 'x; one' 'q\nsee two\n1 + 2\n3\nx = "q"\n7*6\n42\n5'
	press ctrl-z ctrl-z
	enter edit 'grep("42", one); grep("7", one)' '7*6'
	click $(cell 1 1) right
	enter edit 'selected; find' 'see\nsee'
	click $(cell 5 1) right
	enter edit 'focus; editing; text' 'two\ntwo\nother'
	enter edit 'twin = two; open twin; replace = "an"; two; twin' 'other\nanother'

	enter edit 'one = "aaaa bbbb cccc dddd eeee ffff gggg hhhh iiii "; one = {one, "jj", "jj kkkk llll\n"}; open one; grep("j\x6aj", screen)' 'jjjj kkkk llll'
	press ctrl-home down right right shift-x
	enter edit 'grep("X", one); line' 'aaaa bbbb cccc dddd eeee ffff gggg hhhh iiii jjXjj kkkk llll\n1'
	enter edit 'one = "a\nb\nc\nd\ne\nf\ng\nh\ni\nj\nk\nl\nm\nn\no\np\nq"; one = {one, "qq\nr\ns\nt\nu\nv\nw\nx\ny\nz", "z\n"}; grep("q\x71q", screen)' ''
	press ctrl-home
	button true wheel-down
	button false wheel-down
	enter edit 'grep("q\x71q", screen); line' 'qqq\n1'
	press ctrl-end
	enter edit 'grep("z\x7a", screen); line' 'zz\n27'
	press pgup
	enter edit 'line' 13

	enter edit 'nib'
	press h i
	enter edit 'nib'
	enter edit 'text1; close text2; close text1; names' 'hi\ntwo one x twin text1'
	enter edit 'open one; find = "zz"; open grep; focus; line' 'grep\n26'
	press backspace backspace q
	enter edit 'find; line; selected' 'q\n17\nq'
	enter edit 'one = "fig\nplum\nfig tree\n"; find = "fig"; windows = "one 48x16+662+6\ngrep 48x12+662+430\n"; found; line' 'fig\nfig tree\n1'
	enter edit 'grep("\x33: fig", screen)' '3: fig tree'
	click 690 503
	enter edit 'focus; line' 'one\n3'
}

compiler()
{
	boot
	ready
	enter cc 'open hello.c'
	press i n t spc m a i n shift-9 v o i d shift-0 ret shift-bracket_left ret p u t shift-9
	press w i r e shift-9 shift-apostrophe p r i n t shift-apostrophe comma 1 4 shift-0 comma shift-apostrophe h i shift-apostrophe comma 2 shift-0 ret shift-bracket_right
	enter cc 'errors; grep(")\x0f \x0ee\x0ex\x0ep\x0ee\x0ec\x0et", screen) == ""; names' '3: expected ;\n0\nhello.c'
	press up end semicolon
	enter cc 'errors; names; hello = program; hello(); names' 'program hello.c\nhi\nprogram hello.c hello'
	enter cc 'hello; print = "\n"' 'hi'
	press ctrl-r
	count cc '^hi$' 1
	press left left left backspace ctrl-end ctrl-r
	enter cc 'errors; line; program()' '3: expected )\n3\nhi'
	enter cc 'open cc; go = 1; focus; line' 'hello.c\n1'
	enter cc 'all = cc("int main(void)\n{\n\tchar text[99];\n\tint out = wire(\"out\", OUT);\n\tlong n = title(text, \"a\") + scrolled(\"\\x1b[6~\", 0, 30, 10) * 100;\n\n\tvisit(wire(\"visit\", OUT | TEXT | EVENT), \"1\");\n\tput(out, &n, 8);\n}\n"); all(); cut all' 902
	click 690 447
	enter cc 'focus; line' 'hello.c\n3'
	press ctrl-z right backspace 3
	enter cc 'hello(); program()' 'hi\nhi\0000'
}

windows()
{
	boot
	ready
	enter wm 'windows; focus; cpu' 'wires 32x5+6+6\nconsole 52x25+6+158\nconsole\nno wire cpu'
	enter wm 'grep({"9 161 644 620 ", 0}, screen) != ""; grep({"9 9 404 140 ", 0}, screen) != ""' '1\n0'
	drag 300 160 330 200
	drag 683 200 563 296
	enter wm 'grep("console", windows)' 'console 42x21+36+294'
	drag 39 797 27 749
	enter wm 'grep("console", windows)' 'console 43x19+24+294'
	click 200 50
	enter wm 'focus' wires
	press 5 ret
	expect wm 5 5
	enter wm 'focus' console
	press shift-left
	enter wm 'key == "\x1b[1;2D"' 1
	press ctrl-home ctrl-shift-delete
	enter wm 'key == "\x1b[3;6~"' 1
	point 73 79
	button true right
	enter wm 'click; focus; grep("nib\x10", screen) != ""' 'wires\n2 4 2 2\nconsole\n0'
	point 87 102
	enter wm 'click' 'wires\n0 5 3 2'
	button false right
	enter wm 'click' 'wires\n0 5 3 0'
	button true wheel-down
	button false wheel-down
	enter wm 'keys == "wires\n\x1b[S"; focus' '1\nconsole'
	click 1000 300 right
	enter wm 'grep("nib\x10", screen) != ""; focus' '1\nconsole'
	press esc
	enter wm 'grep("nib\x10", screen) != ""' 0
	click 1000 300 right
	click 1040 532
	enter wm 'focus; grep("clock", windows)' 'clock\nclock 8x1+422+6'
	press ctrl-f
	enter wm 'grep("clock", windows)' 'clock 104x32+0+0'
	click 640 400 right
	enter wm 'grep("nib\x10", screen) != ""' 0
	click 3 400 right
	click 40 440
	enter wm 'grep("clock", windows)' 'clock 104x32+0+0'
	click 640 200
	enter wm 'grep("clock", windows)' 'clock 8x1+422+6'
	press ctrl-n
	enter wm 'focus' wires
	press ctrl-w
	enter wm 'windows' 'console 43x19+24+294\nclock 8x1+422+6'
	enter wm 'open notes.txt'
	press h i
	enter wm 'notes.txt; focus; grep("notes", windows); names' 'hi\nnotes.txt\nnotes.txt 48x16+574+6\nnotes.txt'
	click 480 30
	press o
	enter wm 'focus; notes.txt' 'notes.txt\nhio'
	click 900 600 right
	click 930 472
	click 1000 700
	enter wm 'grep("notes", windows)' 'notes.txt 48x16+574+6'
	click 900 600 right
	click 930 472
	click 800 200
	enter wm 'focus; notes.txt; grep("notes", windows)' 'clock\nhio'
	enter wm 'windows = "clock 9x2+-500+5\nnope 3x4+1+2\n"; focus; windows' 'clock\nclock 9x2+-86+5\nnope 4x4+1+2'
	press backspace
	enter wm 'focus; grep("clock", windows); grep("view", wires) != ""' 'console\nclock 9x2+-86+5\n1'
	enter wm 'windows = "console 52x25+-500+158\n"'
	point 145 781
	button true
	point 25 781
	point 145 781
	button false
	enter wm 'windows' 'console 52x25+-500+158'
	enter wm 'windows = "wires 32x5 32,36\nconsole 160,0 52x25\n"; windows' 'wires 32x5+6+6\nconsole 52x25+6+158'
	enter wm 'open two.txt; open cc; open grep; windows' 'wires 32x5+6+6\nconsole 52x25+6+158\ntwo.txt 48x16+662+6\ncc 32x3+662+422\ngrep 48x12+670+478'
	point 1266 786
	button true
	press ctrl-f
	point 1206 746
	button false
	enter wm 'grep("grep", windows)' 'grep 104x32+0+0'
	press ctrl-f
	enter wm 'grep("grep", windows)' 'grep 48x12+670+478'
	enter wm 'slow = cc("int main(void)\n{\n\tlong n, all = 0;\n\tint in = wire(\"mouse.button\", IN | EVENT), out = wire(\"print\", OUT | TEXT | EVENT);\n\n\tfor (;; wait()) {\n\t\tfor (n = 0; n < 50000000; n++)\n\t\t\t;\n\t\tget(in, &n, 8);\n\t\tall += n;\n\t\tif (all == 3 && !n)\n\t\t\tput(out, \"three\\n\", 6);\n\t}\n}\n"); errors; open slow'
	click 1200 780
	click 1200 780
	click 1200 780
	count wm '^three$' 1
	enter wm 'open mouse.button; cut slow'
	enter wm 'grep("mouse.button 0", screen) != ""' 1
	press ctrl-w ctrl-w ctrl-w ctrl-w ctrl-w ctrl-w
	enter wm '{"(", windows, screen, focus, ")"}' '()'
	press 6 ret
	expect wm 6 6
	enter wm 'windows' 'console 52x25+6+158'
}

mouse()
{
	boot
	ready
	enter mouse 'grep("print  \x20  sh", screen) != ""' 1
	point 73 79
	button true wheel-down
	button false wheel-down
	enter mouse 'grep("print \x20 \x20 sh", screen) != ""' 0
	button true wheel-up
	button false wheel-up
	enter mouse 'grep("print  \x20 \x20sh", screen) != ""' 1
	enter mouse 'programs' 'sh wm nib show cc grep lc calc sort swap cal clock net fetch web draw plot install'
	click 589 375 right
	enter mouse 'focus; windows' 'clock\nwires 32x5+6+6\nconsole 52x25+6+158\nclock 8x1+422+6'
	click 30 31 right
	enter mouse 'focus' time
	enter mouse 'open errors; windows = "errors 16x1+422+6\n"'
	enter mouse 'grep("\x0f\x65rrors", screen)' '\0017errors'
	enter mouse 'print = "top\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n"' 'top\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n'
	enter mouse 'one = "grep(\"t\\x6fp\", screen) != \"\""; open one; windows = "console 52x25+6+158\none 48x9+662+6\n"'
	click 700 47 middle
	point 200 400
	for turn in 1 2 3 4; do
		button true wheel-up
		button false wheel-up
	done
	click 700 47 middle
	enter mouse 'one' 'grep("t\\x6fp", screen) != ""\n1\n0'
	enter mouse 'open console'
	point 200 400
	button true wheel-up
	button false wheel-up
	button true wheel-up
	button false wheel-up
	press 6 ret
	expect mouse 6 6
}

small()
{
	machine='-vga none -device VGA,edid=on,xres=800,yres=600'
	boot
	ready
	enter small 'open notes; windows' 'wires 32x5+6+6\nconsole 52x17+6+158\nnotes 48x11+190+6'
	enter small 'windows = "wires 32x5+6+6\nconsole 52x17+6+158\ngone 48x11+190+6\n"; open more'
	enter small 'grep("more", windows)' 'more 48x11+190+6'
	enter small 'windows = "console 60x33+6+6\n"; windows' 'console 60x23+6+6'
}

at()
{
	echo $((25 + $1 * 12)) $((183 + $2 * 24))
}

console()
{
	boot
	ready
	drag $(at 11 0) $(at 18 0)
	press ctrl-c
	enter console 'copied' netlist
	press ctrl-v
	press ret
	expect console netlist 'no wire netlist'
	enter console 'grep("\x11", screen); 5' 5
	click $(at 3 0)
	click $(at 3 0)
	press ctrl-c
	enter console 'copied' welcome
	click $(at 3 1)
	click $(at 3 1)
	click $(at 3 1)
	enter console 'grep("\x11", screen)' '> \0021copied\0021'
	press ctrl-c
	enter console 'copied' copied
	click $(at 3 5) middle
	expect console 'grep("\x11", screen); 5' 5
	press 1 ctrl-x 2 ret
	expect console "$(printf '1\b \b2')" 2
	enter console 'copied = "3 +\t4\n5"'
	press ctrl-v
	press ret
	expect console '3 + 4' '7\n> 5\n5'
	press ctrl-l ctrl-a ctrl-c
	seen=$((seen + 3))
	enter console 'copied' '>'
	enter console 'open help; "right"' right
	click 750 31
	click 750 31
	press ctrl-c
	enter console 'copied; focus' 'hello.c\nhelp'
	enter console 'grep("nex\x74, full", screen)' 'ctrl-n f w          next, full, close'
}

shell()
{
	boot
	ready
	enter shell 'lc silk; lc(silk); {lc silk, "\n"}' '5\n5\n5'
	enter shell 'grep "up  " silk != ""; silk | grep "cpu" | lc; n = silk | lc; n; "a\nb" | lc()' '1\n1\n5\n2'
	enter shell 'lc silk silk' 'too many values for lc'
	enter shell 'a = "x"; a "y"' 'no program a'
	enter shell 'silk |' 'expected a name'
	enter shell 'open = "help"; focus; close help; focus' 'help\nconsole'
	enter shell 'b.c = a; open b.c; cut a; b.c; focus; a' 'x\nb.c\nno wire a'
	enter shell 'close b.c; cut b.c; cut n'
	printf 'los\t\r' >&4
	expect shell 'lost ' 0
	printf 'mo\t\tx\r' >&4
	expect shell "$(printf 'mouse.\nmouse.x mouse.y mouse.button mouse.wheel \n> mouse.x')" 0
	printf 'nothing\t\r' >&4
	expect shell nothing 'no wire nothing'
	enter shell '1 + 2' 3
	enter shell 5 5
	printf '\033[A\r' >&4
	expect shell 5 5
	printf '1\033[A\r' >&4
	expect shell '1 + 2' 3
	enter shell 'history | grep "lost"' 'lost \nhistory | grep "lost"'
	printf '5 - 23\033[1;5D1\r' >&4
	expect shell "$(printf '5 - 23\b\b123\b\b')" '-118'
	printf '7\025 8\r' >&4
	expect shell "$(printf '7\b \b 8')" 8
}

programs()
{
	boot
	ready
	enter programs 'text3 = "#include <stdio.h>\n\nint main() {\n\tprintf(\"hello netlist\");\n\treturn 0;\n}\n"; run text3' 'hello netlist'
	enter programs 'cc text3; cc(text3); hello = cc text3; hello; hello(); hello text3' 'hello netlist\nhello netlist\nhello netlist\nhello netlist\nhello netlist'
	enter programs 'hello | lc; run hello; x = hello | grep "netlist"; x' '1\nhello netlist\nhello netlist'
	enter programs 'bad = "#include <stdio.h>\nint main() {\n\tprintf(\"hi\", nope);\n}\n"; run bad' '3: unknown name nope'
	enter programs 'ask = "#include <stdio.h>\nint main(void)\n{\n\tchar name[20];\n\tint age;\n\n\tprintf(\"name? \");\n\tscanf(\"%19s\", name);\n\tprintf(\"age? \");\n\tif (scanf(\"%d\", &age) == 1)\n\t\tprintf(\"%s is %d\\n\", name, age + 1);\n}\n"'
	printf 'run ask\rada\r41\r' >&4
	expect programs 'run ask' 'name? ada\nage? 41\nada is 42'
	enter programs 'null = "#include <stdio.h>\nint main() {\n\tint *p = NULL;\n\tprintf(\"before\");\n\t*p = 1;\n}\n"'
	printf 'run null\r' >&4
	count programs '^null: fault 0xe at 0x' 1
	printf 'run ask\rada\r' >&4
	sleep 0.5
	printf '\003' >&4
	count programs 'age? $' 1
	sleep 0.3
	skip
	enter programs 5 5
	enter programs 'long = "#include <stdio.h>\nint main() {\n\tfor (int i = 0; i < 5000; i++)\n\t\tprintf(\"%d\\n\", i);\n}\n"'
	printf 'fast = cc long; fast | lc; run long\r' >&4
	count programs '^[0-9]*$' 5001
	enter programs lost 0
	enter programs 'long = "#include <stdio.h>\nint main() {\n\tfor (;;)\n\t\tputs(\"on\");\n}\n"'
	printf 'run long\r' >&4
	sleep 1
	printf '\003' >&4
	sleep 1
	skip
	enter programs '6; lost' '6\n0'
	enter programs 'open text3'
	press ctrl-r
	count programs '^hello netlist$' 1
	enter programs 'ask = cc ask; ask "bob 7"; ask "eve"' 'name? age? bob is 8\nname? age? '
	enter programs 'c = "#include <stdio.h>\n#include <stdlib.h>\n#define MAX(a, b) ((a) > (b) ? (a) : (b))\n#define SUM 1 + \\\n\t2\nunion word { int all; char part[4]; };\nstruct pair { char *name; int (*run)(int, int); };\nint add(int a, int b) { return a + b; }\nint mul(int a, int b) { return a * b; }\n"'
	enter programs 'c = {c, "int down(const void *a, const void *b) { return *(int *)b - *(int *)a; }\nint n = 3, *at = &n;\nstruct pair pairs[] = { { \"add\", add }, { .run = mul, .name = \"mul\" } };\n"}'
	enter programs 'c = {c, "int main(void)\n{\n\tint v[] = { 5, 9, 7 }, i = 0;\n\tunion word w = { 0x41424344 };\n\n\tqsort(v, 3, sizeof *v, down);\nagain:\n\tprintf(\"%d \", v[i]);\n\tif (++i < MAX(n, 1))\n\t\tgoto again;\n"}'
	enter programs 'c = {c, "\tfor (i = 0; i < 2; i++)\n\t\tprintf(\"%s %d \", pairs[i].name, pairs[i].run(*at, 4));\n\tprintf(\"%c %#x %d\\n\", w.part[0], w.part[1], SUM);\n}\n"}; run c' '9 7 5 add 7 mul 12 D 0x43 3'
	enter programs 'c = "#include <stdio.h>\nint main() {\n\tgoto end;\n}\n"; run c' '3: no label end'
}

language()
{
	boot
	ready
	enter language 'real = "#include <stdio.h>\n#include <math.h>\nfloat half(float x) { return x / 2; }\nint main(void)\n{\n\tdouble sum = 0;\n\n\tfor (int i = 1; i <= 1000; i++)\n\t\tsum += 1.0 / i;\n\tprintf(\"%.10f %g %e\\n\", sum, half(5), sqrt(2) * sin(1));\n\tprintf(\"%d"'
	enter language 'real = {real, " %.3f %s\\n\", (int)-3.99, pow(2, 0.5), 0.1 + 0.2 == 0.3 ? \"same\" : \"not\");\n}\n"}'
	enter language 'run real' '7.4854708606 2.5 1.190020e+00\n-3 1.414 not'
	enter language 'odd = "#include <stdio.h>\n#include <stdarg.h>\n#include <stdlib.h>\n#define SHOW(form, ...) printf(\"%s = \" form \"\\n\", #form, ##__VA_ARGS__)\n#if defined(SHOW) && 2 > 1\nstruct bits { unsigned a : 3; int b : 5; } x = { 9, -3 };\n#else\n#error no\n#"'
	enter language 'odd = {odd, "endif\nstruct v { double x, y; int n; };\nstruct v add(struct v a, struct v b) { return (struct v){ a.x + b.x, a.y + b.y, .n = a.n + b.n }; }\nint sum(int n, ...) { va_list l; int t = 0; va_start(l, n); while (n--) t += va_arg(l, int"}'
	enter language 'odd = {odd, "); va_end(l); return t; }\nextern int late[];\nint grid(int n) { int g[n][3]; g[n - 1][2] = late[1]; return g[n - 1][2] + (int)sizeof g[0]; }\nint late[] = { [1] = 7, 8 };\nint main(void)\n{\n\tstruct v r = add((struct v){ 1, 2, 3 }, (st"}'
	enter language 'odd = {odd, "ruct v){ .y = 0.5 });\n\n\tSHOW(\"%d %d\", x.a, x.b);\n\tprintf(\"%g %g %d\\n\", r.x, r.y, r.n);\n\tprintf(\"%d %d %s\\n\", sum(8, 1, 2, 3, 4, 5, 6, 7, 8), grid(4), _Generic(1.0f, float: \"float\", default: \"?\"));\n}\n"}'
	enter language 'run odd' '"%d %d" = 1 -3\n1 2.5 3\n36 19 float'
	enter language 'files = "#include <stdio.h>\n#include <string.h>\nint main(void)\n{\n\tchar line[40];\n\tint n = 0;\n\tFILE *f = fopen(\"list.txt\", \"w\");\n\n\tfprintf(f, \"%s\\n%d\\n\", \"one\", 2);\n\tfclose(f);\n\tf = fopen(\"list.txt\", \"a\");\n\tfputs(\"three\\n\", f);\n\tfclose(f);\n"'
	enter language 'files = {files, "\tf = fopen(\"list.txt\", \"r\");\n\twhile (fgets(line, sizeof line, f))\n\t\tn += strlen(line);\n\tprintf(\"%d %s\\n\", n, fopen(\"nothing\", \"r\") ? \"there\" : \"not there\");\n}\n"}'
	enter language 'run files; list.txt' '12 not there\none\n2\nthree'
	enter language 'add.h = "int add(int a, int b);\n#define THREE 3\n"'
	enter language 'add.c = "#include \"add.h\"\nint add(int a, int b) { return a + b; }\n"'
	enter language 'main.c = "#include <stdio.h>\n#include \"add.h\"\n#include \"add.c\"\nint main(void) { printf(\"%d\\n\", add(THREE, 4)); }\n"'
	enter language 'run main.c' 7
	enter language 'source = "int main(char *me)\n{\n\tint out = wire(\"bad1\", OUT | INT), tick = wire(\"seconds\", IN | INT);\n\tdouble x = 1.25, y;\n\tlong bad = 0, n;\n\n\tfor (;;) {\n\t\ty = x;\n\t\tfor (int i = 0; i < 3000000; i++)\n\t\t\ty = y * 0.5 + x * 0.5;\n\t\tbad += y != x;"'
	enter language 'source = {source, "\n\t\tn = bad * 1000 + 1;\n\t\tput(out, &n, sizeof n);\n\t\tget(tick, &n, sizeof n);\n\t}\n}\n"}'
	enter language 'spin1 = cc(source); open spin1'
	enter language 'source = "int main(char *me)\n{\n\tint out = wire(\"bad2\", OUT | INT), tick = wire(\"seconds\", IN | INT);\n\tdouble x = -7.5, y;\n\tlong bad = 0, n;\n\n\tfor (;;) {\n\t\ty = x;\n\t\tfor (int i = 0; i < 3000000; i++)\n\t\t\ty = y * 0.5 + x * 0.5;\n\t\tbad += y != x;"'
	enter language 'source = {source, "\n\t\tn = bad * 1000 + 1;\n\t\tput(out, &n, sizeof n);\n\t\tget(tick, &n, sizeof n);\n\t}\n}\n"}'
	enter language 'spin2 = cc(source); open spin2'
	sleep 2
	enter language 'bad1; bad2; run real' '1\n1\n7.4854708606 2.5 1.190020e+00\n-3 1.414 not'
	enter language 'close spin1; close spin2; lost' 0
}

tools()
{
	boot
	ready
	enter tools 'calc "10 / 4"; calc "2 * (3 + 4) - 0.5"; calc "2 / 3"; calc "1 / 0"' '2.5\n13.5\n0.6667\n1 / 0'
	enter tools 'bills = "rent 500\nfood 12.50 * 4 =\nback -20\ntotal =\nhalf total / 2 =\n\nin 7\ntotal =\nx ="; calc bills' 'rent 500\nfood 12.50 * 4 = 50\nback -20\ntotal = 530\nhalf total / 2 = 265\n\nin 7\ntotal = 7\nx ='
	enter tools 'open bills; results' '2: 50\n4: 530\n5: 265\n8: 7'
	enter tools 'grep("=\x0f", screen)' 'food 12.50 * 4 =\0017 50\ntotal =\0017 530\nhalf total / 2 =\0017 265\ntotal =\0017 7'
	enter tools 'sort "pear\napple 10\napple 9\nfig"; "b\na\n" | sort' 'apple 9\napple 10\nfig\npear\na\nb'
	enter tools 'swap "a" "oo" "banana"; swap "x" "y" "none"; swap "" "y" "none"; swap "an" "" "banana"' 'boonoonoo\nnone\nnone\nba'
	enter tools 'list = "b\na"; open list; list = sort(); list = swap "a" "c"; list' 'c\nb'
}

lists()
{
	boot
	ready
	enter lists 'todo = "[ ] milk\n\t[x] bread\nplain\n"; open todo'
	press end ret t e a
	enter lists 'todo' '[ ] milk\n[ ] tea\n\t[x] bread\nplain'
	press ret ret
	enter lists 'todo; line' '[ ] milk\n[ ] tea\n\n\t[x] bread\nplain\n3'
	press backspace
	press ctrl-t
	enter lists 'grep("tea", todo); grep("\x0f[x]", screen)' '[x] tea\n\0017[x] tea\0016 '
	click $(cell 1 3)
	enter lists 'grep("bread", todo); line' '\t[x] bread\n3'
	click $(cell 9 3)
	enter lists 'grep("bread", todo); line' '\t[ ] bread\n3'
	press ctrl-end up ctrl-t home end ctrl-t ctrl-t
	enter lists 'grep("plain", todo); line' '[ ] plain\n4'
	enter lists 'todo = "int f() {"'
	press ctrl-end ret a semicolon ret shift-bracket_right ret b
	enter lists 'todo == "int f() {\n\ta;\n}\nb"' 1
	enter lists 'todo = "one\ntwo\nthree\n"'
	press ctrl-home end ret
	enter lists 'todo == "one\n\ntwo\nthree\n"' 1
	press ctrl-z home shift-down shift-down tab
	enter lists 'todo == "\tone\n\ttwo\nthree\n"; selected == "\tone\n\ttwo\n"' '1\n1'
	press shift-tab ctrl-home ctrl-down
	enter lists 'todo; line' 'two\none\nthree\n2'
	press ctrl-up ctrl-up ctrl-d
	enter lists 'todo; line' 'one\none\ntwo\nthree\n2'
	press ctrl-z ctrl-z
	enter lists 'todo; line' 'two\none\nthree\n2'
}

calendar()
{
	machine='-rtc base=2026-02-27T23:59:35'
	boot
	midnight=$(($(date +%s) + 30))
	ready
	enter calendar 'open cal; date; focus' '2026-02-27\ncal'
	enter calendar 'grep({"[", "27]"}, screen); grep({"febr", "uary"}, screen)' ' 23 24 25 26[27]28\n<   february 2026    >'
	click 933 31
	enter calendar 'grep({"mar", "ch"}, screen)' '<     march 2026     >'
	click 693 103
	enter calendar 'focus' mar2.2026
	press x
	enter calendar 'mar2.2026; names; grep("\x11", screen)' 'x\nmar2.2026\n \0021 2\0021  3  4  5  6  7  8'
	enter calendar 'open cal'
	press right
	enter calendar 'grep({"apr", "il"}, screen)' '<     april 2026     >'
	sleep $((midnight - $(date +%s)))
	enter calendar 'date; grep({"[", "28]"}, screen)' '2026-02-28\n 23 24 25 26 27[28]'
	enter calendar 'day = "#include <stdio.h>\nint main() {\n\tprintf(\"%ld\", time(0) / 86400);\n}\n"; run day' 20512
}

interrupted()
{
	boot
	until grep -aqs 'BdsDxe: starting' "$dir/serial"; do
		sleep 0.01
	done
	pid=$(pgrep -P $qemu)
	for turn in $(seq $1); do
		kill -STOP $pid
		sleep $2
		kill -CONT $pid
		for spin in $(seq $3); do
			:
		done
	done
	ready
	enter late '1 + 1' 2
	halt
}

late()
{
	interrupted 8 0.25 10000
	interrupted 30 0.3 1000
}

net()
{
	printf 'HTTP/1.0 200 OK\r\nContent-Type: text/html\r\n\r\n<title>one</title><p>a &amp; b <a href=/x>there</a>' > "$dir/page"
	{ printf 'HTTP/1.0 200 OK\r\n\r\n'; seq 9000; } > "$dir/long"
	{ printf 'HTTP/1.0 200 OK\r\n\r\n'; seq 20000; } > "$dir/longer"
	printf 'GIF89a\050\000\050\000\200\000\000\310\036\036\000\000\000\054\000\000\000\000\050\000\050\000\000\002\047\204\217\251\313\355\017\243\234\264\332\213\263\336\274\373\017\206\342H\226\346\211\246\352\312\266\356\013\307\362L\327\366\215\347\372\316\043\005\000\073' > "$dir/red"
	echo '<a href=http://10.0.2.101><img src=http://10.0.2.107 alt=gone></a><img src=http://10.0.2.104 alt=broken>' > "$dir/images"
	printf 'HTTP/1.0 302 on\r\nLocation: ../a\r\n\r\n' > "$dir/round"
	printf 'HTTP/1.0 404 no\r\n\r\nno' > "$dir/none"
	printf 'while read line && [ ${#line} -gt 1 ]; do\n\t:\ndone\ncat "$1"\n' > "$dir/serve"
	printf 'HTTP/1.0 200 OK\r\nContent-Length: 9\r\n\r\nfour' > "$dir/cut"
	user=user,id=n,restrict=on
	for name in 1:page 2:long 3:longer 4:none 5:cut 6:round 7:red 8:images; do
		user="$user,guestfwd=tcp:10.0.2.10${name%:*}:80-cmd:sh $dir/serve $dir/${name#*:}"
	done
	for card in e1000 e1000e; do
		machine="-M q35 -device $card,netdev=n,romfile="
		boot
		ready
		enter $card 'fetch "10.0.2.101"' '<title>one</title><p>a &amp; b <a href=/x>there</a>'
		enter $card 'a = fetch "10.0.2.102/x"; lc a; grep "8999" a' '9000\n8999'
		enter $card 'fetch "10.0.2.103"' 'too long'
		enter $card 'fetch "10.0.2.104"' 'not found'
		enter $card 'fetch "10.0.2.105"' 'cut off'
		enter $card 'fetch "https://10.0.2.101"' 'https is not supported'
		enter $card 'fetch ""' 'bad address'
		enter $card 'fetch "10.0.2.106"' 'too many redirects'
		enter $card 'open web; keys = "web\n10.0.2.101"; keys = "web\n\n"'
		enter $card 'grep("th\x65re", screen) != ""; lost' '1\n0'
		enter $card 'keys = "web\n10.0.2.108"; keys = "web\n\n"'
		sleep 1
		enter $card 'grep("\x13web", screen) != ""; grep("br\x6fken", screen) != ""; grep("g\x6fne", screen) != ""' '1\n1\n0'
		click 690 80
		sleep 1
		enter $card 'grep("th\x65re", screen) != ""; grep("\x13web", screen) != ""' '1\n0'
		enter $card 'keys = "web\n\x15"; keys = "web\na b&"; keys = "web\n\n"'
		sleep 0.5
		enter $card 'grep("wiby.me/?q=a+b%26+-http\x73", screen) != ""; lost' '1\n0'
		halt
	done
	machine= user=
	boot
	ready
	enter none 'fetch "example.com"' 'no network'
	halt
}

pictures()
{
	boot
	ready
	enter pictures 'n = 3; open n; n = 9; n = -2; windows' 'wires 32x5+6+6\nconsole 52x25+6+158\nn 16x6+662+6'
	enter pictures 'n.picture' 'n.picture is a picture'
	enter pictures 'x = n.picture' 'n.picture is a picture'
	enter pictures 'close n; open draw; drawing != ""' 0
	drag 700 60 800 200
	enter pictures 'drawing != ""; lost' '1\n0'
	enter pictures 'grep("draw 40x16", windows) != ""' 1
	halt
}

installer()
{
	partition ours 4M 54F90043-8FC5-42A3-B361-FCE2E111AB75
	truncate -s 64M "$dir/hd"
	truncate -s 16M "$dir/tiny"
	truncate -s 64M "$dir/used"
	printf x | dd of="$dir/used" bs=1 seek=66000000 conv=notrunc status=none
	cp "$dir/used" "$dir/before"
	for name in hd tiny used; do
		machine="$machine -drive if=none,id=$name,format=raw,file=$dir/$name -device nvme,serial=$name,drive=$name"
	done
	boot ours
	ready
	enter install 'n = 5; notes = "one\n"; install' '1  64 MB  empty\n2  16 MB  empty\n3  64 MB  in use\n4  4 MB  names only'
	enter install 'install 2' 'the disk is too small'
	enter install 'install 3' 'the disk is not empty'
	enter install 'install 4' 'the disk is not empty'
	enter install 'install 5' 'no such disk'
	enter install 'install 1' 'installed on disk 1'
	enter install 'n = n + 1; install' '1  64 MB  netlist\n2  16 MB  empty\n3  64 MB  in use\n4  4 MB  names only'
	halt
	cmp "$dir/used" "$dir/before"
	PATH=$PATH:/usr/sbin sfdisk -Vq "$dir/hd"
	machine=
	boot ours
	again install
	enter install 'n' 5
	halt
	mv "$dir/disk/EFI" "$dir/EFI"
	boot hd
	again install
	enter install 'n; notes' '6\none'
	enter install 'install 1' 'installed on disk 1'
	enter install 'n = 7; install' '1  64 MB  netlist'
	halt
	boot hd
	again install
	enter install 'n; lost' '7\n0'
	halt
}

failed=0
for name in wires disk full foreign editor compiler windows mouse small late console shell programs language tools lists calendar net pictures installer; do
	( part $name ) &
	parts="$parts $!"
done
for part in $parts; do
	wait $part || failed=1
done
exit $failed
