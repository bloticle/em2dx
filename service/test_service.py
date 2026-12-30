import unittest
from unittest.mock import patch
from concurrent.futures import ThreadPoolExecutor
from tempfile import TemporaryDirectory
from pathlib import Path
from inventory import Store,Refused
from server import App
import secrets

A,B,C=map(str,range(76561197960265730,76561197960265733))
def rid(): return secrets.token_hex(16)


class Test(unittest.TestCase):
    def setUp(self):
        self.tmp=TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.now=1800000000
        self.path=Path(self.tmp.name)/"test.db"
        self.event=dict(id="trial",credits=12,sales=[[self.now,self.now+5,1]]*5+[[self.now+5,self.now+10,2]])
        self.restart()

    def restart(self):
        self.db=Store(self.path,self.event,lambda:self.now)
        self.app=App(self.db,"http://127.0.0.1:8771")

    def do(self,who,cmd): return self.db.run(who,rid(),cmd)
    def board(self,who): return self.do(who,"board 0").splitlines()[0].split()
    def stock(self):
        for who,i in [(A,0),(B,1),(C,2)]:
            for _ in range(4): self.do(who,"buy "+str(i))
        for who,peer in [(A,B),(B,A),(A,C),(C,A)]: self.do(who,"share "+peer)
    def offer(self): return self.do(A,f"offer {B} 200000 010000")

    def test_no_overlap(self):
        self.stock()
        self.offer()
        self.restart()
        self.assertIn("1 "+A+" 0 open 010000 200000",self.do(B,"board 0"))
        key=rid()
        self.assertEqual(self.db.run(B,key,"accept 1"),"Traded")
        self.restart()
        self.assertEqual(self.db.run(B,key,"accept 1"),"Traded")
        self.assertEqual(self.board(A)[7:9],["2","1"])
        self.assertEqual(self.board(B)[7:9],["2","3"])
        with self.assertRaises(Refused): self.do(B,"accept 1")

    def test_parallel(self):
        self.stock()
        self.offer()
        self.do(C,f"offer {A} 001000 100000")
        self.assertEqual(len(self.do(A,"board 0").splitlines()),3)
        self.do(B,"decline 1")
        self.do(B,f"offer {A} 010000 100000")
        self.do(B,"withdraw 3")
        self.assertIn("withdrawn",self.do(A,"board 0"))
        self.assertEqual(self.board(A)[13],"3")

    def test_race(self):
        self.stock()
        self.offer()
        def race(x):
            try:return self.do(*x)
            except Refused:return "Stale"
        with ThreadPoolExecutor(2) as pool:
            results=list(pool.map(race,[(A,"withdraw 1"),(B,"accept 1")]))
        self.assertEqual(results.count("Stale"),1)
        self.assertEqual(self.board(A)[5],self.board(B)[5])

    def test_counter(self):
        self.stock()
        self.offer()
        with self.assertRaises(Refused): self.do(C,"accept 1")
        with self.assertRaises(Refused): self.do(B,"counter 1 040000 100000")
        self.assertIn(" open ",self.do(A,"board 0"))
        self.do(B,"counter 1 010000 100000")
        self.do(A,"accept 2")
        self.assertEqual(self.board(A)[7:9],["3","1"])

    def test_windows(self):
        key=rid()
        with self.assertRaises(Refused): self.do(A,"buy 5")
        self.db.run(A,key,"buy 0")
        self.now+=5
        self.db.run(A,key,"buy 0")
        with self.assertRaises(Refused): self.do(A,"buy 0")
        self.do(A,"buy 5")
        self.assertEqual(self.board(A)[4],"9")
        self.assertEqual(self.board(A)[7],"1")

    def test_invitation(self):
        self.do(A,"share "+B)
        self.assertIn("Invite "+A,self.do(B,"board 0"))
        self.assertNotIn("Invite",self.do(C,"board 0"))
        self.do(B,"share "+A)
        self.assertNotIn("Invite",self.do(B,"board 0"))

    def test_privacy(self):
        self.stock()
        self.do(A,"unshare "+B)
        with self.assertRaises(Refused): self.offer()
        self.assertEqual(self.do(B,"board "+A).split()[19],"0")

    def test_reservations(self):
        self.stock()
        self.offer()
        with self.assertRaises(Refused): self.offer()
        self.assertEqual(self.board(A)[13],"1")
        self.now+=604801
        self.assertEqual(self.board(A)[13],"3")

    @patch.dict("os.environ",STEAM_WEB_API_KEY="fixture")
    def test_steam(self):
        with patch("server.verify_steam",return_value=B) as verify:
            with self.assertRaises(Refused):self.app.api("",f"ticket {A} aabb")
            verify.return_value=A
            token=self.app.api("",f"ticket {A} aabb").split()[1]
            self.assertTrue(self.app.api("Bearer "+token,"- board 0").startswith("Board "+A))
            with self.assertRaises(Refused):self.app.api("",f"ticket {A} aabb")
            self.app.api("Bearer "+token,"logout")
            with self.assertRaises(Refused):self.app.api("Bearer "+token,"- board 0")

if __name__=="__main__": unittest.main()
