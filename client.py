# System głosowania - klient (Python 3, tkinter)
# Uruchomienie: python client.py

import select
import socket
import tkinter as tk
from tkinter import messagebox


class App:
    def __init__(self, root):
        self.root = root
        self.sock = None
        self.buffer = b""        # odebrane dane, które nie tworzą jeszcze całej linii
        self.poll_ids = []       # id ankiet w kolejności z listy
        self.current = None      # id aktualnie wyświetlanej ankiety
        self.choice = tk.IntVar()

        root.title("System głosowania")
        self.build_login()
        self.build_main()
        self.login_frame.pack(padx=20, pady=20)

    # ---------- okna ----------

    def build_login(self):
        self.login_frame = tk.Frame(self.root)
        self.host = self.add_entry("Adres serwera", "127.0.0.1", 0)
        self.port = self.add_entry("Port", "1100", 1)
        self.login = self.add_entry("Login", "", 2)
        tk.Button(self.login_frame, text="Połącz", command=self.connect).grid(
            row=3, column=0, columnspan=2, pady=10)

    def add_entry(self, label, value, row):
        tk.Label(self.login_frame, text=label).grid(row=row, column=0, sticky="w")
        entry = tk.Entry(self.login_frame)
        entry.insert(0, value)
        entry.grid(row=row, column=1, padx=5, pady=2)
        return entry

    def build_main(self):
        self.main_frame = tk.Frame(self.root)

        left = tk.Frame(self.main_frame)
        left.pack(side="left", fill="y", padx=10, pady=10)
        tk.Label(left, text="Ankiety").pack()
        self.poll_list = tk.Listbox(left, width=35, height=15, exportselection=False)
        self.poll_list.pack(fill="y", expand=True)
        self.poll_list.bind("<<ListboxSelect>>", self.join)
        tk.Button(left, text="Nowa ankieta", command=self.create_window).pack(pady=5)

        self.poll_frame = tk.Frame(self.main_frame, width=350)
        self.poll_frame.pack(side="left", fill="both", expand=True, padx=10, pady=10)
        self.clear_poll()

    # Usuwa wyświetloną ankietę
    def clear_poll(self):
        self.current = None
        for widget in self.poll_frame.winfo_children():
            widget.destroy()
        tk.Label(self.poll_frame, text="Wybierz ankietę z listy").pack()

    def create_window(self):
        window = tk.Toplevel(self.root)
        window.title("Nowa ankieta")
        tk.Label(window, text="Pytanie").pack()
        question = tk.Entry(window, width=40)
        question.pack(padx=10)
        tk.Label(window, text="Odpowiedzi (każda w osobnej linii)").pack()
        answers = tk.Text(window, width=40, height=6)
        answers.pack(padx=10)

        def create():
            lines = [a.strip() for a in answers.get("1.0", "end").splitlines()]
            lines = [a for a in lines if a]
            if not question.get().strip() or len(lines) < 2:
                messagebox.showerror("Błąd", "Podaj pytanie i co najmniej 2 odpowiedzi",
                                     parent=window)
                return
            self.send("CREATE", question.get().strip(), *lines)
            window.destroy()

        tk.Button(window, text="Utwórz", command=create).pack(pady=10)

    # ---------- komunikacja ----------

    def connect(self):
        if not self.login.get().strip():
            messagebox.showerror("Błąd", "Podaj login")
            return
        if self.sock is None:
            try:
                address = (self.host.get(), int(self.port.get()))
                self.sock = socket.create_connection(address, timeout=5)
            except (OSError, ValueError, OverflowError) as error:
                messagebox.showerror("Błąd połączenia", str(error))
                return
            self.buffer = b""
            self.root.after(100, self.receive)
        self.send("LOGIN", self.login.get().strip())

    def send(self, *fields):
        # znak | rozdziela pola protokołu, więc nie może wystąpić w tekście
        line = "|".join(str(f).replace("|", "/") for f in fields)
        try:
            self.sock.sendall((line + "\n").encode())
        except OSError:
            pass  # zerwane połączenie wykryje receive()

    # Wywoływana co 100 ms: odbiera dane bez blokowania okna
    def receive(self):
        try:
            while select.select([self.sock], [], [], 0)[0]:
                data = self.sock.recv(4096)
                if not data:
                    raise ConnectionError
                self.buffer += data
        except OSError:
            self.disconnected()
            return

        self.root.after(100, self.receive)
        while b"\n" in self.buffer:
            line, self.buffer = self.buffer.split(b"\n", 1)
            self.handle(line.decode(errors="replace").split("|"))

    def handle(self, f):
        if f[0] == "ERROR":
            messagebox.showerror("Błąd", f[1])
        elif f[0] == "OK" and f[1] == "LOGIN":
            self.login_frame.pack_forget()
            self.main_frame.pack(fill="both", expand=True)
            self.root.title("System głosowania - " + self.login.get().strip())
            self.send("LIST")
        elif f[0] == "OK" and f[1] == "CREATE":
            self.current = int(f[2])
            self.choice.set(0)
            self.send("JOIN", self.current)
        elif f[0] == "OK" and f[1] == "VOTE":
            messagebox.showinfo("Głosowanie", "Głos został oddany")
        elif f[0] == "POLLS":
            self.show_polls(f[1:])
        elif f[0] == "RESULTS" and int(f[1]) == self.current:
            self.show_results(f[2], f[3:])

    def disconnected(self):
        self.sock.close()
        self.sock = None
        self.clear_poll()
        messagebox.showerror("Błąd", "Utracono połączenie z serwerem")
        self.main_frame.pack_forget()
        self.login_frame.pack(padx=20, pady=20)

    # ---------- ankiety ----------

    def join(self, event):
        selected = self.poll_list.curselection()
        if selected:
            self.current = self.poll_ids[selected[0]]
            self.choice.set(0)
            self.send("JOIN", self.current)

    def vote(self):
        if self.choice.get() == 0:
            messagebox.showerror("Błąd", "Wybierz odpowiedź")
            return
        self.send("VOTE", self.current, self.choice.get())

    def show_polls(self, f):
        # f = [id, pytanie, id, pytanie, ...]
        self.poll_ids = [int(i) for i in f[0::2]]
        self.poll_list.delete(0, "end")
        for poll_id, question in zip(self.poll_ids, f[1::2]):
            self.poll_list.insert("end", f"{poll_id}. {question}")
        if self.current in self.poll_ids:
            self.poll_list.selection_set(self.poll_ids.index(self.current))

    def show_results(self, question, f):
        # f = [odpowiedź, liczba głosów, odpowiedź, liczba głosów, ...]
        for widget in self.poll_frame.winfo_children():
            widget.destroy()

        answers = f[0::2]
        votes = [int(v) for v in f[1::2]]
        total = sum(votes)

        tk.Label(self.poll_frame, text=question, font=("Arial", 14),
                 wraplength=330).pack(anchor="w")
        for number, (answer, count) in enumerate(zip(answers, votes), start=1):
            percent = 100 * count // total if total else 0
            tk.Radiobutton(self.poll_frame, text=f"{answer}: {count} ({percent}%)",
                           variable=self.choice, value=number,
                           wraplength=300, justify="left").pack(anchor="w")
        tk.Label(self.poll_frame, text=f"Liczba głosów: {total}").pack(anchor="w", pady=5)
        tk.Button(self.poll_frame, text="Głosuj", command=self.vote).pack(anchor="w")


root = tk.Tk()
App(root)
root.mainloop()
