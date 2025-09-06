#include "env_table.h"
#include <stdlib.h>
#include <string.h>
#include <stdint.h>


// --- util ---

static int rehash(t_env_table *t, size_t newcap);

static int ensure_grow(t_env_table *t){
    // 負荷係数 ~0.66 超で拡張
    if ((t->size + 1) * 3 >= t->cap * 2) {
        return rehash(t, t->cap ? (t->cap << 1) : 8);
    }
    return 0;
}

// --- x以上の最小の2の累乗を返す ---
static size_t next_pow2(size_t x) {
    size_t p = 1;
    size_t target = (x < 8) ? 8 : x;

    while (p < target) {
        p <<= 1;
    }
    return p;
}

// --- FNV-1a 64bit ハッシュ（unsigned long に収める）---
static unsigned long fnv1a(const char *s) {
    uint64_t h = 1469598103934665603ULL; // offset basis

    for (; *s; ++s) {
        h ^= (unsigned char)*s;
        h *= 1099511628211ULL;           // FNV prime
    }
    return (unsigned long)h;
}

// --- strdup 相当（malloc + コピー）---
static char *xstrdup(const char *s) {
    size_t n = strlen(s);
    char *p = (char *)malloc(n + 1);

    if (!p)
        return NULL;

    memcpy(p, s, n + 1); // +1 で終端もコピー
    return p;
}



static int pair_set(t_env_pair *p, const char *k, const char *v){
    char *nk=xstrdup(k);
    if(!nk)
        return -1;
    char *nv=NULL;
    if(v){ 
        nv=xstrdup(v);
        if(!nv){
            free(nk); 
            return -1; 
        }
    }
    free(p->key);
    free(p->val);
    p->key=nk;
    p->val=nv;
    p->tomb=0;
    return 0;
}

int env_table_set(t_env_table *t, const char *key, const char *val)
{
    if(!key || !*key)
        return 0;
    if(ensure_grow(t) == -1)
        return -1;

    unsigned long h = fnv1a(key);
    size_t idx = h & (t->cap - 1);
    size_t first_tomb = (size_t)-1;

    while (1) {
        t_env_pair *p = &t->a[idx];
        if (!p->key) {
            if (first_tomb != (size_t)-1)
                p = &t->a[first_tomb];
            if (pair_set(p, key, val) == -1)
                return -1;
            t->size++;
            return 0;
        } else if (p->tomb)
        {
            if (first_tomb == (size_t)-1)
                first_tomb = idx;
        }
        else if (strcmp(p->key, key) == 0) {
            return pair_set(p, key, val);  // 既存上書き
        }
        idx = (idx + 1) & (t->cap - 1);
    }
}


int rehash(t_env_table *t, size_t newcap) {
    size_t i;
    t_env_pair *old = t->a;
    size_t oldcap   = t->cap;

    // 新しい配列を確保
    t_env_pair *na = (t_env_pair *)calloc(newcap, sizeof(t_env_pair));
    if (!na)
        return -1;

    // テーブル差し替え
    t->a   = na;
    t->cap = newcap;
    t->size = 0;

    // 古いエントリを再挿入
    for (i = 0; i < oldcap; i++) {
        t_env_pair *p = &old[i];
        if (p->key && !p->tomb) {
            unsigned long h = fnv1a(p->key);
            size_t idx = h & (t->cap - 1);

            while (t->a[idx].key && !t->a[idx].tomb) {
                idx = (idx + 1) & (t->cap - 1);
            }

            if (pair_set(&t->a[idx], p->key, p->val) == -1) {
                free(p->key);
                free(p->val);
                return -1;  // 呼び出し側で destroy する前提
            }

            t->size++;
            free(p->key);
            free(p->val);
        }
    }

    // 古い配列を解放
    free(old);
    return 0;
}



int env_table_init(t_env_table *t, size_t cap_hint){
    size_t cap=next_pow2(cap_hint);
    t->a=(t_env_pair*)calloc(cap, sizeof(t_env_pair));
    if(!t->a)
        return -1;
    t->cap=cap;
    t->size=0;
    return 0;
}


void env_table_destroy(t_env_table *t){
    size_t i;
    if(!t || !t->a) 
        return;
    for(i=0;i<t->cap;i++)
    { 
        free(t->a[i].key); 
        free(t->a[i].val);
    } 
        free(t->a); 
        t->a=NULL;
        t->cap=0;
        t->size=0;
}

const char *env_table_get(const t_env_table *t, const char *key){
    size_t cap = t->cap;
    if (cap == 0) 
        return NULL;
    unsigned long h = fnv1a(key);
    size_t idx = h & (cap - 1);
    size_t start = idx;

    while (1) {
        const t_env_pair *p = &t->a[idx];
        if (!p->key) {
            if (!p->tomb) 
                return NULL;     // 空 & tombstone でない → 未登録
        } else if (!p->tomb && strcmp(p->key, key) == 0) {
            return p->val;                 // 見つかった
        }
        idx = (idx + 1) & (cap - 1);
        if (idx == start) 
            return NULL;     // 一周 → 見つからず
    }
}

int env_table_load_envp(t_env_table *t, char **envp)
{
    size_t i;
    for(i=0; envp && envp[i]; ++i)
    {
        char *eq=strchr(envp[i],'=');
        if(!eq)
        { // まれだが KEY 単独のスロットも扱う
            if(env_table_set(t, envp[i], NULL)==-1) return -1;
        }else
        {
            size_t klen=(size_t)(eq - envp[i]);
            char *k=(char*)malloc(klen+1); 
            if(!k) return -1; 
            memcpy(k, envp[i], klen); 
            k[klen]='\0';
            const char *v=eq+1; 
            int rc=env_table_set(t, k, v); 
            free(k); 
            if(rc==-1) 
                return -1;
        }
    }
    return 0;
}


int env_table_unset(t_env_table *t, const char *key){
    size_t cap = t->cap; if (cap == 0) return 0;
    unsigned long h = fnv1a(key);
    size_t idx = h & (cap - 1);
    size_t start = idx;

    while (1) {
        t_env_pair *p = &t->a[idx];
        if (!p->key) {
            if (!p->tomb) 
                return 0;        // 空 & tombstone でない → 未登録
        } else if (!p->tomb && strcmp(p->key, key) == 0) 
        {
            free(p->key); 
            free(p->val);
            p->key = NULL; 
            p->val = NULL;  // tombstone を立てる
            p->tomb = 1;
            t->size--;
            return 1;
        }
        idx = (idx + 1) & (cap - 1);
        if (idx == start) 
            return 0;        // 一周 → 見つからず
    }
}


char **env_table_to_envp(const t_env_table *t){
    size_t i, n = 0; 

    // まず有効なエントリ数を数える
    for (i = 0; i < t->cap; i++) {
        if (t->a[i].key && !t->a[i].tomb) 
            n++;
    }
    // n+1（NULLターミネータ分）のポインタ配列を確保
    char **out = (char **)calloc(n + 1, sizeof(char *)); 
    if (!out) 
        return NULL;
    size_t j = 0; 
    for (i = 0; i < t->cap; i++) {
        if (t->a[i].key && !t->a[i].tomb) {
            const char *k = t->a[i].key; 
            const char *v = t->a[i].val ? t->a[i].val : "";
            size_t lk = strlen(k), lv = strlen(v); 
            // "KEY=VAL" 形式の文字列を作る
            char *kv = (char *)malloc(lk + 1 + lv + 1); 
            if (!kv) {
                // 途中まで確保したものを解放して終了
                size_t m; 
                for (m = 0; m < j; m++) free(out[m]); 
                free(out); 
                return NULL;
            }
            memcpy(kv, k, lk);
            kv[lk] = '=';
            memcpy(kv + lk + 1, v, lv + 1);  // +1 は終端の '\0' もコピー
            out[j++] = kv;
        }
    }
    out[j] = NULL;  // NULLターミネータ
    return out;
}



void env_table_foreach(const t_env_table *t, t_env_iter_cb cb, void *ud){
    size_t i;
    for (i = 0; i < t->cap; i++) {
        if (t->a[i].key && !t->a[i].tomb) {
            cb(t->a[i].key, t->a[i].val, ud);
        }
    }
}
