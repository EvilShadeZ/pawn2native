// MySQL (against fake_mysql.py), Whirlpool, PawnPlus with hooks and tasks, and Pawn.RakNet.
#include <open.mp>
#include <PawnPlus>
#include <pp_foreach>
#include <pp_hooks>
#include <a_mysql>
#include <Pawn.RakNet>

native WP_Hash(buffer[], len, const str[]);

new MySQL:gDb;
new List:gList;

forward OnRows(tag, const text[]);
forward OnWait(n);
forward OnFinish();
forward Compiled(n);
forward Paused(n);

hook OnGameModeInit()
{
	print("hooked OnGameModeInit");
	return 1;
}

public OnGameModeInit()
{
	print("OnGameModeInit");
	return 1;
}

public OnRows(tag, const text[])
{
	new rows = cache_num_rows(), id, name[24];
	printf("query callback %d '%s' rows %d", tag, text, rows);
	for (new i = 0; i < rows; i++)
	{
		cache_get_value_name_int(i, "id", id);
		cache_get_value_name(i, "name", name);
		printf("  row %d id %d name %s", i, id, name);
	}
	mysql_tquery(gDb, "BAD QUERY", "OnRows", "ds", 2, "never");
	return 1;
}

public OnQueryError(errorid, const error[], const callback[], const query[], MySQL:handle)
{
	printf("query error %d '%s' callback %s query '%s'", errorid, error, callback, query);
	SetTimerEx("OnWait", 20, false, "d", 5);
	return 1;
}

waitTwice(n)
{
	for (new i = 0; i < 2; i++)
	{
		task_await(task_ms(30));
		printf("after await %d of %d", i, n);
	}
	return n * 2;
}

// gives its task a result early and never pauses, so it is compiled
public Compiled(n)
{
	printf("compiled yields %d", task_yield(n + 1));
	print("compiled after yield");
	return n + 2;
}

// the same, but pauses afterwards, so it is compiled until then
public Paused(n)
{
	printf("paused yields %d", task_yield(n + 1));
	wait_ms(20);
	print("paused after wait");
	return n + 2;
}

bindBoth(n)
{
	new Task:a = task_new(), Task:b = task_new();
	task_keep(a, true), task_keep(b, true);
	new r = task_bind(a, "Compiled", "d", n);
	printf("bind compiled %d state %d result %d", r, _:task_state(a), task_get_result(a));
	r = task_bind(b, "Paused", "d", n);
	printf("bind paused %d state %d result %d", r, _:task_state(b), task_get_result(b));
	task_delete(a), task_delete(b);
	return n;
}

public OnWait(n)
{
	printf("bound %d", bindBoth(n * 10));
	print("before await");
	new r = waitTwice(n);
	printf("await returned %d", r);
	SetTimer("OnFinish", 20, false);
	return 1;
}

public OnFinish()
{
	new a[2], i = 2;
	print("before bad index");
	a[i] = 1;
	return a[0];
}

main()
{
	print("plugins start");
	gList = list_new();
	for (new i = 0; i < 5; i++) list_add(gList, i * i);
	list_remove(gList, 1);
	list_add_str(gList, "pawnplus text");
	new s[32], total;
	list_get_str(gList, 4, s);
	for (new i = 0; i < 4; i++) total += list_get(gList, i);
	printf("list size %d total %d find %d str '%s'", list_size(gList), total, list_find(gList, 9), s);
	new arr[3] = {7, 8, 9}, back[3];
	new Map:m = map_new();
	map_set_arr(m, 5, arr);
	map_get_arr(m, 5, back);
	printf("map has %d size %d arr %d %d %d", map_has_key(m, 5), map_size(m), back[0], back[1], back[2]);
	map_delete(m);
	list_delete(gList);
	printf("list valid %d", list_valid(gList));

	new hash[129];
	WP_Hash(hash, sizeof hash, "abc");
	printf("whirlpool %s", hash);

	new BitStream:bs = BS_New(), n, Float:f, bits;
	BS_WriteValue(bs, PR_UINT16, 1234, PR_FLOAT, 5.5, PR_STRING8, "rak");
	BS_GetNumberOfBitsUsed(bs, bits);
	BS_ReadValue(bs, PR_UINT16, n, PR_FLOAT, f, PR_STRING8, s);
	printf("bitstream bits %d: %d %.2f '%s' send %d", bits, n, f, s, PR_SendRPC(bs, 3, 32));
	BS_Delete(bs);
	printf("bitstream handle after delete %d", _:bs);

	new MySQLOpt:opt = mysql_init_options(), q[96];
	mysql_set_option(opt, SERVER_PORT, 17792);
	gDb = mysql_connect("127.0.0.1", "poc", "poc", "poc", opt);
	printf("mysql errno %d", mysql_errno(gDb));
	mysql_format(gDb, q, sizeof q, "SELECT * FROM t WHERE a='%e' AND b=%d AND c=%.1f", "it's", 3, 2.5);
	print(q);
	mysql_tquery(gDb, q, "OnRows", "ds", 1, "hello");
}
