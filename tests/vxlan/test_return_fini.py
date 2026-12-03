"""Execute the real fini body against list-lock and reference-release contracts."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]

class ReturnFiniTest(unittest.TestCase):
    def test_shared_flow_list_detaches_under_lock_before_releasing_refs(self):
        source = (ROOT / "target/linux/airoha/files/drivers/net/ethernet/airoha/airoha_vxlan_return_live_impl.h").read_text()
        start = source.index("static void airoha_vxlan_return_fini(")
        end = source.index("\nstatic int airoha_vxlan_return_show", start)
        body = source[start:end]
        prelude = r"""
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
struct list_head { struct list_head *next, *prev; };
#define LIST_HEAD(name) struct list_head name = { &name, &name }
#define container_of(p,t,m) ((t *)((char *)(p)-offsetof(t,m)))
#define list_for_each_entry_safe(p,n,h,m) \
 for (p=container_of((h)->next,__typeof__(*p),m), n=container_of(p->m.next,__typeof__(*p),m); \
      &p->m!=(h); p=n,n=container_of(n->m.next,__typeof__(*n),m))
static int locked, freed, ppe_lock;
static struct list_head *shared;
static void spin_lock_bh(int *p) { (void)p; assert(!locked); locked=1; }
static void spin_unlock_bh(int *p) { (void)p; assert(locked); locked=0; }
static void list_del(struct list_head *n) {
 assert(locked || shared->next==shared); /* shared mutations require ppe_lock */
 n->prev->next=n->next; n->next->prev=n->prev;
}
static void list_splice_init(struct list_head *h, struct list_head *g) {
 assert(locked);
 if(h->next==h)return;
 g->next=h->next; g->prev=h->prev; g->next->prev=g; g->prev->next=g;
 h->next=h->prev=h;
}
struct airoha_return_flow { struct list_head node; };
struct airoha_vxlan { struct {
 bool enabled,post_registered,ingress_registered;
 int post,ingress,work,vdev; void *lookup,*refresh;
 struct list_head flows;
} ret; };
static int init_net;
#define WRITE_ONCE(a,b) ((a)=(b))
static void nf_unregister_net_hook(int *n,int *h){(void)n;(void)h;}
static void cancel_delayed_work_sync(int *w){(void)w;}
static void dev_put(int d){(void)d;}
static void airoha_vxlan_return_flush_locked(struct airoha_vxlan *v){(void)v;assert(locked);}
static void airoha_vxlan_return_free(struct airoha_return_flow *f){
 assert(!locked); assert(shared->next==shared); freed++; free(f);
}
static void __symbol_put(const char *n){(void)n;assert(!locked);}
"""
        main = r"""
int main(void) {
 struct airoha_vxlan v={0};
 struct airoha_return_flow *a=calloc(1,sizeof(*a)),*b=calloc(1,sizeof(*b));
 shared=&v.ret.flows;
 shared->next=&a->node; shared->prev=&b->node;
 a->node.prev=shared; a->node.next=&b->node;
 b->node.prev=&a->node; b->node.next=shared;
 v.ret.enabled=v.ret.post_registered=v.ret.ingress_registered=true;
 airoha_vxlan_return_fini(&v);
 assert(!v.ret.enabled && !locked && freed==2 && shared->next==shared);
 return 0;
}
"""
        scratch = Path("/data/tmp/ponwrt-vxlan/tests")
        scratch.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=scratch) as directory:
            c = Path(directory) / "fini.c"
            binary = Path(directory) / "fini"
            c.write_text(prelude + body + main)
            subprocess.run(["cc", "-std=gnu11", "-Wno-unused-function", str(c), "-o", str(binary)], check=True)
            subprocess.run([str(binary)], check=True)

if __name__ == "__main__":
    unittest.main()
